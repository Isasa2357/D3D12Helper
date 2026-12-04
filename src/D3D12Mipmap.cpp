#include <D3D12Helper/D3D12Gpu/D3D12Mipmap.hpp>
#include <D3D12Helper/D3D12Framework/D3D12Helpers.hpp>

#include <D3D12Helper/D3D12Core/D3D12Barrier.hpp>
#include <D3D12Helper/D3D12Framework/D3D12ComputePipeline.hpp>
#include <D3D12Helper/D3D12Framework/D3D12DescriptorAllocator.hpp>
#include <D3D12Helper/D3D12Gpu/D3D12View.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace D3D12CoreLib {

UINT CalculateMipLevelCount(UINT width, UINT height) noexcept {
    if (width == 0 || height == 0) return 0;
    UINT levels = 1;
    while (width > 1 || height > 1) {
        width = std::max(1u, width / 2u);
        height = std::max(1u, height / 2u);
        ++levels;
    }
    return levels;
}

D3D12MipLevelInfo GetMipLevelInfo(UINT baseWidth, UINT baseHeight, UINT mipLevel) {
    const UINT maxLevels = CalculateMipLevelCount(baseWidth, baseHeight);
    if (maxLevels == 0) throw std::runtime_error("GetMipLevelInfo: width and height must be > 0");
    if (mipLevel >= maxLevels) throw std::runtime_error("GetMipLevelInfo: mipLevel is out of range");
    D3D12MipLevelInfo info;
    info.width = baseWidth;
    info.height = baseHeight;
    for (UINT i = 0; i < mipLevel; ++i) {
        info.width = std::max(1u, info.width / 2u);
        info.height = std::max(1u, info.height / 2u);
    }
    return info;
}

bool IsMipLevelValid(UINT baseWidth, UINT baseHeight, UINT mipLevel) noexcept {
    return mipLevel < CalculateMipLevelCount(baseWidth, baseHeight);
}

bool IsMipmappedTexture(const D3D12Resource& texture) noexcept {
    return texture.Get() && texture.GetDesc().MipLevels > 1;
}

D3D12Resource CreateMipmappedTexture2D(D3D12Core& core, UINT width, UINT height, DXGI_FORMAT format, UINT16 mipLevels, D3D12_RESOURCE_STATES initialState, D3D12_RESOURCE_FLAGS flags) {
    if (width == 0 || height == 0) throw std::runtime_error("CreateMipmappedTexture2D: width and height must be > 0");
    if (format == DXGI_FORMAT_UNKNOWN) throw std::runtime_error("CreateMipmappedTexture2D: format must not be UNKNOWN");
    const UINT fullLevels = CalculateMipLevelCount(width, height);
    const UINT16 resolvedMipLevels = (mipLevels == 0) ? static_cast<UINT16>(fullLevels) : mipLevels;
    if (resolvedMipLevels == 0 || resolvedMipLevels > fullLevels) throw std::runtime_error("CreateMipmappedTexture2D: invalid mipLevels");
    return CreateTexture2D(core, width, height, format, initialState, flags, 1, resolvedMipLevels);
}

void ValidateMipmappedTexture(const D3D12Resource& texture, const char* functionName, UINT minMipLevels) {
    const char* fn = functionName ? functionName : "ValidateMipmappedTexture";
    if (!texture.Get()) throw std::runtime_error(std::string(fn) + ": null texture");
    const auto desc = texture.GetDesc();
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) throw std::runtime_error(std::string(fn) + ": texture is not Texture2D");
    if (desc.MipLevels < minMipLevels) throw std::runtime_error(std::string(fn) + ": texture does not have enough mip levels");
    const UINT maxLevels = CalculateMipLevelCount(static_cast<UINT>(desc.Width), desc.Height);
    if (desc.MipLevels > maxLevels) throw std::runtime_error(std::string(fn) + ": texture has invalid mip level count");
}

namespace {
constexpr char mipShader[] = R"(
Texture2D<float4> source : register(t0);
RWTexture2D<float4> target : register(u0);
cbuffer Options : register(b0) { uint srgb; }

float3 ToLinear(float3 x) {
    return lerp(x / 12.92, pow((x + 0.055) / 1.055, 2.4), step(0.04045, x));
}
float3 ToSrgb(float3 x) {
    return lerp(12.92 * x, 1.055 * pow(max(x, 0), 1.0 / 2.4) - 0.055, step(0.0031308, x));
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    uint2 dstSize, srcSize;
    target.GetDimensions(dstSize.x, dstSize.y);
    if (any(id.xy >= dstSize)) return;
    source.GetDimensions(srcSize.x, srcSize.y);
    // Area weights include the last row and column of an odd-sized mip.
    float2 lo = float2(id.xy * srcSize) / dstSize;
    float2 hi = float2((id.xy + 1) * srcSize) / dstSize;
    float4 sum = 0;
    for (int y = int(floor(lo.y)); y < int(ceil(hi.y)); ++y) {
        for (int x = int(floor(lo.x)); x < int(ceil(hi.x)); ++x) {
            float2 p = float2(x, y);
            float2 w = min(hi, p + 1) - max(lo, p);
            float4 sampleValue = source.Load(int3(x, y, 0));
            if (srgb) sampleValue.rgb = ToLinear(sampleValue.rgb);
            sum += sampleValue * (w.x * w.y);
        }
    }
    sum /= (hi.x - lo.x) * (hi.y - lo.y);
    if (srgb) sum.rgb = ToSrgb(sum.rgb);
    target[id.xy] = sum;
}
)";

DXGI_FORMAT MipStorageFormat(DXGI_FORMAT format) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R8_UNORM:
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_R16_UNORM:
    case DXGI_FORMAT_R16G16_UNORM:
    case DXGI_FORMAT_R16_FLOAT:
    case DXGI_FORMAT_R16G16_FLOAT:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
    case DXGI_FORMAT_R32G32_FLOAT:
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return format;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

void CopyMip(ID3D12GraphicsCommandList* cmd, ID3D12Resource* dst, UINT dstIndex,
             ID3D12Resource* src, UINT srcIndex) {
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = dst;
    from.pResource = src;
    to.Type = from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.SubresourceIndex = dstIndex;
    from.SubresourceIndex = srcIndex;
    cmd->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
}
} // namespace

bool IsMipGenerationSupported(ID3D12Device* device, DXGI_FORMAT format) noexcept {
    const auto storage = MipStorageFormat(format);
    if (!device || storage == DXGI_FORMAT_UNKNOWN) return false;
    D3D12_FEATURE_DATA_FORMAT_SUPPORT caps{};
    caps.Format = storage;
    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &caps, sizeof(caps))) &&
        (caps.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_LOAD) &&
        (caps.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE);
}

void GenerateMips(D3D12Core& core, D3D12Resource& texture) {
    ValidateMipmappedTexture(texture, "GenerateMips", 1);
    const auto desc = texture.GetDesc();
    if (desc.MipLevels == 1) return;
    auto* device = core.GetDevice();
    if (desc.SampleDesc.Count != 1 || !IsMipGenerationSupported(device, desc.Format))
        throw std::invalid_argument("GenerateMips: unsupported texture format or sample count");

    const auto storage = MipStorageFormat(desc.Format);
    static const auto shader = CompileShaderFromSource_D3DCompile(mipShader, "main", "cs_5_0", "GenerateMips");
    D3D12ComputePipeline pipeline;
    ComputePipelineDesc pipelineDesc{};
    pipelineDesc.numSrvs = pipelineDesc.numUavs = pipelineDesc.numRootConstantValues = 1;
    pipeline.InitializeWithTemplate(device, shader, pipelineDesc);

    // A private chain also permits generation on caller textures without UAV or SRV flags.
    const UINT width = static_cast<UINT>(desc.Width);
    auto scratch = CreateTexture2D(core, width, desc.Height, storage, D3D12_RESOURCE_STATE_COMMON,
        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, 1, desc.MipLevels);
    D3D12DescriptorAllocator allocator;
    allocator.Initialize(device, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 * (desc.MipLevels - 1), true);
    auto views = allocator.AllocateRange(2 * (desc.MipLevels - 1));
    for (UINT mip = 1; mip < desc.MipLevels; ++mip) {
        const auto srv = MakeTexture2DSrvDesc(scratch, storage, mip - 1, 1);
        const auto uav = MakeTexture2DUavDesc(scratch, storage, mip);
        device->CreateShaderResourceView(scratch.Get(), &srv, views.Cpu(2 * mip - 2));
        device->CreateUnorderedAccessView(scratch.Get(), nullptr, &uav, views.Cpu(2 * mip - 1));
    }

    auto ctx = core.CreateDirectContext();
    ctx.Reset();
    auto* cmd = ctx.GetCommandList();
    auto* heap = allocator.GetHeap();
    cmd->SetDescriptorHeaps(1, &heap);
    pipeline.Bind(ctx);
    cmd->SetComputeRoot32BitConstant(pipeline.RootConstantsIndex(), storage != desc.Format, 0);
    const auto transition = [&](ID3D12Resource* resource, UINT sub, D3D12_RESOURCE_STATES before,
                                D3D12_RESOURCE_STATES after) {
        if (before != after) ctx.ResourceBarrier(MakeTransitionBarrier(resource, before, after, sub));
    };
    const auto original = texture.GetState();
    for (UINT slice = 0; slice < desc.DepthOrArraySize; ++slice) {
        const UINT base = slice * desc.MipLevels;
        transition(texture.Get(), base, original, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(scratch.Get(), 0, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
        CopyMip(cmd, scratch.Get(), 0, texture.Get(), base);
        transition(texture.Get(), base, D3D12_RESOURCE_STATE_COPY_SOURCE, original);
        transition(scratch.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        for (UINT mip = 1; mip < desc.MipLevels; ++mip) {
            transition(scratch.Get(), mip, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            cmd->SetComputeRootDescriptorTable(pipeline.SrvTableIndex(), views.Gpu(2 * mip - 2));
            cmd->SetComputeRootDescriptorTable(pipeline.UavTableIndex(), views.Gpu(2 * mip - 1));
            const auto size = GetMipLevelInfo(width, desc.Height, mip);
            cmd->Dispatch((size.width + 7) / 8, (size.height + 7) / 8, 1);
            transition(scratch.Get(), mip - 1, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
            transition(scratch.Get(), mip, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
            transition(texture.Get(), base + mip, original, D3D12_RESOURCE_STATE_COPY_DEST);
            CopyMip(cmd, texture.Get(), base + mip, scratch.Get(), mip);
            transition(texture.Get(), base + mip, D3D12_RESOURCE_STATE_COPY_DEST, original);
            const auto next = mip + 1 == desc.MipLevels ? D3D12_RESOURCE_STATE_COMMON : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
            transition(scratch.Get(), mip, D3D12_RESOURCE_STATE_COPY_SOURCE, next);
        }
    }
    ctx.Close();
    ID3D12CommandList* lists[] = {cmd};
    core.DirectQueue().ExecuteCommandLists(1, lists);
    core.DirectQueue().WaitIdle();
}

} // namespace D3D12CoreLib
