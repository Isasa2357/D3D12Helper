#include <D3D12Helper/D3D12Processing/D3D12ChromaKeyProcessor.hpp>
#include <D3D12Helper/D3D12Processing/D3D12ProcessingShaderCache.hpp>
#include <D3D12Helper/D3D12Processing/D3D12TextureViews.hpp>
#include <D3D12Helper/D3D12Framework/D3D12Helpers.hpp>
#include <D3D12Helper/D3D12Core/D3D12Barrier.hpp>

#include <cmath>
#include <utility>

namespace D3D12CoreLib::Processing {
namespace {

struct Constants {
    UINT width, height;
    INT srcX, srcY, dstX, dstY;
    float tolerance, softness;
    float keyColor[3];
    UINT outputMode;
    UINT method;
    float first, second, padding;
    float foreground[3][4];
};
static_assert(sizeof(Constants) == 112, "ChromaKeyConstants layout");

DXGI_FORMAT KeyViewFormat(DXGI_FORMAT resource, DXGI_FORMAT requested) {
    const auto view = requested == DXGI_FORMAT_UNKNOWN ? resource : requested;
    if ((view == DXGI_FORMAT_R8G8B8A8_UNORM && (resource == view || resource == DXGI_FORMAT_R8G8B8A8_TYPELESS)) ||
        (view == DXGI_FORMAT_B8G8R8A8_UNORM && (resource == view || resource == DXGI_FORMAT_B8G8R8A8_TYPELESS)))
        return view;
    throw UnsupportedFormatError("ChromaKey requires a compatible RGBA8 or BGRA8 UNORM view");
}

Constants MakeConstants(const ChromaKeyDesc& desc, UINT srcW, UINT srcH, UINT dstW, UINT dstH) {
    for (float value : desc.keyColor) {
        if (!std::isfinite(value) || value < 0 || value > 1)
            throw ValidationError("ChromaKey: keyColor must contain finite normalized RGB values");
    }
    if (!std::isfinite(desc.tolerance) || desc.tolerance < 0 ||
        !std::isfinite(desc.softness) || desc.softness < 0)
        throw ValidationError("ChromaKey: tolerance and softness must be finite and nonnegative");
    if (desc.outputMode != ChromaKeyOutputMode::BinaryMatte && desc.outputMode != ChromaKeyOutputMode::KeyedColor &&
        desc.outputMode != ChromaKeyOutputMode::Matte) throw ValidationError("ChromaKey: invalid outputMode");
    const auto src = ResolveRect(desc.srcRect, srcW, srcH);
    const auto dst = ResolveRect(desc.dstRect, dstW, dstH);
    ValidateRectInside(src, srcW, srcH, "ChromaKey", "srcRect");
    ValidateRectInside(dst, dstW, dstH, "ChromaKey", "dstRect");
    if (src.width != dst.width || src.height != dst.height)
        throw ValidationError("ChromaKey: source and destination rectangles must have equal extents");
    Constants data{src.width, src.height, src.x, src.y, dst.x, dst.y, desc.tolerance, desc.softness,
        {desc.keyColor[0], desc.keyColor[1], desc.keyColor[2]}, static_cast<UINT>(desc.outputMode)};
    if (desc.outputMode != ChromaKeyOutputMode::BinaryMatte) return data;
    const auto& b = desc.binary;
    auto unit = [](float v) {
        if (!std::isfinite(v) || v < 0.f || v > 1.f) throw ValidationError("Binary key parameter outside [0,1]");
        return v;
    };
    data.method = static_cast<UINT>(b.method);
    switch (b.method) {
    case BinaryKeyMethod::HueDominance:
        data.first = std::cos(unit(b.hueDegrees / 180.f) * 3.14159265f);
        data.second = unit(b.minExcess); break;
    case BinaryKeyMethod::ChannelDifference:
        data.first = unit(b.screenFraction); data.second = unit(b.balance); break;
    case BinaryKeyMethod::FilteredChroma:
        data.first = unit(b.similarity); data.second = unit(b.neighborWeight); break;
    case BinaryKeyMethod::Polyhedron:
        data.first = unit(b.rgbRadius); data.second = unit(b.protection); break;
    case BinaryKeyMethod::LocalUnmix:
        data.first = unit(b.minBackgroundWeight); data.second = unit(b.maxResidual); break;
    default: throw ValidationError("Invalid binary key method");
    }
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 3; ++c) data.foreground[i][c] = unit(b.foreground[i][c]);
    return data;
}

void Transition(D3D12CommandContext& context, ID3D12Resource* resource,
                D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    if (before != after) context.ResourceBarrier(MakeTransitionBarrier(resource, before, after));
}

} // namespace

void D3D12ChromaKeyProcessor::Initialize(D3D12ProcessingContext& context) {
    D3D12ProcessingShaderCache cache;
    cache.Initialize(context);
    D3D12ComputePipeline pipeline;
    const auto& shader = cache.GetComputeShader("ChromaKeyRgba.hlsl");
    ComputePipelineDesc layout{};
    layout.numSrvs = 1;
    layout.numUavs = 1;
    layout.numRootConstantValues = sizeof(Constants) / sizeof(UINT);
    pipeline.InitializeWithTemplate(context.GetDevice(), shader, layout);
    m_pipeline = std::move(pipeline);
    m_context = &context;
}

void D3D12ChromaKeyProcessor::RecordChromaKey(D3D12CommandContext& context,
    D3D12Resource& src, D3D12Resource& dst, const ChromaKeyDesc& desc, const D3D12ProcessingStateDesc& state) {
    auto states = state;
    if (!states.useExplicitStates) {
        states.useExplicitStates = true;
        states.srcBefore = src.GetState();
        states.dstBefore = dst.GetState();
        states.srcAfter = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        states.dstAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    }
    RecordChromaKeyView(context, D3D12ResourceView(src), D3D12ResourceView(dst), desc, states);
    if (!state.useExplicitStates) {
        src.SetState(states.srcAfter);
        dst.SetState(states.dstAfter);
    }
}

void D3D12ChromaKeyProcessor::RecordChromaKeyView(D3D12CommandContext& context,
    D3D12ResourceView src, D3D12ResourceView dst, const ChromaKeyDesc& desc, const D3D12ProcessingStateDesc& state) {
    if (!m_context || !context.GetCommandList() || !src.Get() || !dst.Get() || src.Get() == dst.Get())
        throw ValidationError("ChromaKey requires an initialized context and distinct input/output resources");
    if (!state.useExplicitStates) throw ValidationError("RecordChromaKeyView requires explicit states");
    const auto input = src.GetDesc();
    const auto output = dst.GetDesc();
    if (input.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || output.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        input.DepthOrArraySize != 1 || output.DepthOrArraySize != 1 ||
        input.SampleDesc.Count != 1 || output.SampleDesc.Count != 1)
        throw ValidationError("ChromaKey requires single-sample, non-array Texture2D resources");
    if ((input.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) || !(output.Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS))
        throw ValidationError("ChromaKey requires an SRV input and UAV output");

    const auto srcFormat = KeyViewFormat(input.Format, desc.srcFormat);
    const auto dstFormat = KeyViewFormat(output.Format, desc.dstFormat);
    const auto constants = MakeConstants(desc, static_cast<UINT>(input.Width), input.Height,
        static_cast<UINT>(output.Width), output.Height);
    auto srv = CreateRgbaTextureViewSetFromView(*m_context, src, true, false, srcFormat);
    auto uav = CreateRgbaTextureViewSetFromView(*m_context, dst, false, true, dstFormat);

    const auto read = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    const auto write = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    Transition(context, src.Get(), state.srcBefore, read);
    Transition(context, dst.Get(), state.dstBefore, write);
    auto* cmd = context.GetCommandList();
    auto* heap = m_context->CbvSrvUavAllocator().GetHeap();
    cmd->SetDescriptorHeaps(1, &heap);
    m_pipeline.Bind(context);
    cmd->SetComputeRootDescriptorTable(m_pipeline.SrvTableIndex(), srv.Gpu(srv.srvIndex));
    cmd->SetComputeRootDescriptorTable(m_pipeline.UavTableIndex(), uav.Gpu(uav.uavIndex));
    cmd->SetComputeRoot32BitConstants(m_pipeline.RootConstantsIndex(), sizeof(constants) / sizeof(UINT), &constants, 0);
    m_pipeline.Dispatch(context, (constants.width + 15) / 16, (constants.height + 15) / 16, 1);
    context.ResourceBarrier(MakeUavBarrier(dst.Get()));
    Transition(context, src.Get(), read, state.srcAfter);
    Transition(context, dst.Get(), write, state.dstAfter);
}

D3D12Resource D3D12ChromaKeyProcessor::CreateOutputTexture(D3D12Core& core, UINT width, UINT height,
    DXGI_FORMAT format, D3D12_RESOURCE_STATES initialState) const {
    if (!m_context || !width || !height) throw ValidationError("ChromaKey: invalid context or output size");
    KeyViewFormat(format, DXGI_FORMAT_UNKNOWN);
    if (format == DXGI_FORMAT_R8G8B8A8_UNORM ? !m_context->SupportsRgba8Uav() : !m_context->SupportsBgra8Uav())
        throw UnsupportedFeatureError("ChromaKey: output format does not support typed UAV stores");
    return CreateTexture2D(core, width, height, format, initialState, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
}

} // namespace D3D12CoreLib::Processing
