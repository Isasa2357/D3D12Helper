#include <D3D12Helper/D3D12Gpu/D3D12View.hpp>

#include <algorithm>
#include <stdexcept>
#include <string>

namespace D3D12CoreLib {
namespace {

void RequireResource(const D3D12Resource& r, const char* fn) {
    if (!r.Get()) throw std::runtime_error(std::string(fn) + ": null resource");
}

void RequireTexture2D(const D3D12Resource& r, const char* fn) {
    RequireResource(r, fn);
    if (r.GetDesc().Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D) {
        throw std::runtime_error(std::string(fn) + ": resource is not Texture2D");
    }
}

void RequireBuffer(const D3D12Resource& r, const char* fn) {
    RequireResource(r, fn);
    if (r.GetDesc().Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) {
        throw std::runtime_error(std::string(fn) + ": resource is not Buffer");
    }
}

DXGI_FORMAT ResolveFormat(const D3D12Resource& r, DXGI_FORMAT f) {
    return (f == DXGI_FORMAT_UNKNOWN) ? r.GetDesc().Format : f;
}

UINT ResolveMipLevels(const D3D12_RESOURCE_DESC& desc, UINT mostDetailedMip, UINT mipLevels, const char* fn) {
    if (mostDetailedMip >= desc.MipLevels) throw std::runtime_error(std::string(fn) + ": mostDetailedMip out of range");
    const UINT available = desc.MipLevels - mostDetailedMip;
    return (mipLevels == UINT_MAX) ? available : std::min(mipLevels, available);
}

} // namespace

bool IsCpuDescriptorValid(D3D12_CPU_DESCRIPTOR_HANDLE handle) noexcept { return handle.ptr != 0; }
bool IsGpuDescriptorValid(D3D12_GPU_DESCRIPTOR_HANDLE handle) noexcept { return handle.ptr != 0; }
bool IsShaderVisibleDescriptor(const D3D12DescriptorHandle& handle) noexcept { return handle.shaderVisible && handle.gpu.ptr != 0; }

D3D12_SHADER_RESOURCE_VIEW_DESC MakeTexture2DSrvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT mostDetailedMip, UINT mipLevels) {
    constexpr const char* fn = "MakeTexture2DSrvDesc";
    RequireTexture2D(texture, fn);
    const auto desc = texture.GetDesc();
    D3D12_SHADER_RESOURCE_VIEW_DESC out = {};
    out.Format = ResolveFormat(texture, format);
    out.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    out.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    out.Texture2D.MostDetailedMip = mostDetailedMip;
    out.Texture2D.MipLevels = ResolveMipLevels(desc, mostDetailedMip, mipLevels, fn);
    out.Texture2D.PlaneSlice = 0;
    out.Texture2D.ResourceMinLODClamp = 0.0f;
    return out;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC MakeTexture2DUavDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT mipSlice) {
    constexpr const char* fn = "MakeTexture2DUavDesc";
    RequireTexture2D(texture, fn);
    if (mipSlice >= texture.GetDesc().MipLevels) throw std::runtime_error(std::string(fn) + ": mipSlice out of range");
    D3D12_UNORDERED_ACCESS_VIEW_DESC out = {};
    out.Format = ResolveFormat(texture, format);
    out.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    out.Texture2D.MipSlice = mipSlice;
    out.Texture2D.PlaneSlice = 0;
    return out;
}

D3D12_RENDER_TARGET_VIEW_DESC MakeTexture2DRtvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT mipSlice) {
    constexpr const char* fn = "MakeTexture2DRtvDesc";
    RequireTexture2D(texture, fn);
    if (mipSlice >= texture.GetDesc().MipLevels) throw std::runtime_error(std::string(fn) + ": mipSlice out of range");
    D3D12_RENDER_TARGET_VIEW_DESC out = {};
    out.Format = ResolveFormat(texture, format);
    out.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    out.Texture2D.MipSlice = mipSlice;
    out.Texture2D.PlaneSlice = 0;
    return out;
}

D3D12_DEPTH_STENCIL_VIEW_DESC MakeTexture2DDsvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT mipSlice, D3D12_DSV_FLAGS flags) {
    constexpr const char* fn = "MakeTexture2DDsvDesc";
    RequireTexture2D(texture, fn);
    if (mipSlice >= texture.GetDesc().MipLevels) throw std::runtime_error(std::string(fn) + ": mipSlice out of range");
    D3D12_DEPTH_STENCIL_VIEW_DESC out = {};
    out.Format = ResolveFormat(texture, format);
    out.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    out.Flags = flags;
    out.Texture2D.MipSlice = mipSlice;
    return out;
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeBufferSrvDesc(const D3D12Resource& buffer, UINT firstElement, UINT numElements, UINT structureByteStride, DXGI_FORMAT format) {
    constexpr const char* fn = "MakeBufferSrvDesc";
    RequireBuffer(buffer, fn);
    if (numElements == 0) throw std::runtime_error(std::string(fn) + ": numElements must be > 0");
    if (format == DXGI_FORMAT_UNKNOWN && structureByteStride == 0) throw std::runtime_error(std::string(fn) + ": structured buffer requires stride");
    D3D12_SHADER_RESOURCE_VIEW_DESC out = {};
    out.Format = format;
    out.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    out.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    out.Buffer.FirstElement = firstElement;
    out.Buffer.NumElements = numElements;
    out.Buffer.StructureByteStride = structureByteStride;
    out.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;
    return out;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC MakeBufferUavDesc(const D3D12Resource& buffer, UINT firstElement, UINT numElements, UINT structureByteStride, DXGI_FORMAT format) {
    constexpr const char* fn = "MakeBufferUavDesc";
    RequireBuffer(buffer, fn);
    if (numElements == 0) throw std::runtime_error(std::string(fn) + ": numElements must be > 0");
    if (format == DXGI_FORMAT_UNKNOWN && structureByteStride == 0) throw std::runtime_error(std::string(fn) + ": structured buffer requires stride");
    D3D12_UNORDERED_ACCESS_VIEW_DESC out = {};
    out.Format = format;
    out.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
    out.Buffer.FirstElement = firstElement;
    out.Buffer.NumElements = numElements;
    out.Buffer.StructureByteStride = structureByteStride;
    out.Buffer.CounterOffsetInBytes = 0;
    out.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_NONE;
    return out;
}

D3D12_CONSTANT_BUFFER_VIEW_DESC MakeConstantBufferViewDesc(const D3D12Resource& buffer, UINT64 byteOffset, UINT sizeBytes) {
    constexpr const char* fn = "MakeConstantBufferViewDesc";
    RequireBuffer(buffer, fn);
    const UINT64 width = buffer.GetDesc().Width;
    if (byteOffset > width) throw std::runtime_error(std::string(fn) + ": byteOffset out of range");
    const UINT resolvedSize = sizeBytes ? sizeBytes : static_cast<UINT>(width - byteOffset);
    if (byteOffset + resolvedSize > width) throw std::runtime_error(std::string(fn) + ": range out of bounds");
    D3D12_CONSTANT_BUFFER_VIEW_DESC out = {};
    out.BufferLocation = buffer.Get()->GetGPUVirtualAddress() + byteOffset;
    out.SizeInBytes = (resolvedSize + 255u) & ~255u;
    return out;
}

bool IsDepthStencilViewFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        return true;
    default:
        return false;
    }
}

bool IsTypelessDepthTextureFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_R32G8X24_TYPELESS:
        return true;
    default:
        return false;
    }
}

DXGI_FORMAT GetTypelessDepthTextureFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
        return DXGI_FORMAT_R32_TYPELESS;
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        return DXGI_FORMAT_R24G8_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
        return DXGI_FORMAT_R16_TYPELESS;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        return DXGI_FORMAT_R32G8X24_TYPELESS;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT GetDepthStencilViewFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
        return DXGI_FORMAT_D32_FLOAT;
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
        return DXGI_FORMAT_D16_UNORM;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT GetDepthShaderResourceViewFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R32_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT:
    case DXGI_FORMAT_R32_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R16_TYPELESS:
    case DXGI_FORMAT_D16_UNORM:
    case DXGI_FORMAT_R16_UNORM:
        return DXGI_FORMAT_R16_UNORM;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT GetStencilShaderResourceViewFormat(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R24G8_TYPELESS:
    case DXGI_FORMAT_D24_UNORM_S8_UINT:
    case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
    case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        return DXGI_FORMAT_X24_TYPELESS_G8_UINT;
    case DXGI_FORMAT_R32G8X24_TYPELESS:
    case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
    case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
    case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        return DXGI_FORMAT_X32_TYPELESS_G8X24_UINT;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}


namespace {
UINT ViewCount(UINT first, UINT count, UINT total) {
    if (first >= total) throw std::out_of_range("First slice is outside the resource");
    if (count == UINT_MAX) return total - first;
    if (!count || count > total - first) throw std::out_of_range("View range is outside the resource");
    return count;
}
} // namespace

D3D12_SHADER_RESOURCE_VIEW_DESC MakeTexture2DArraySrvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT firstSlice, UINT slices, UINT mip, UINT levels) {
    RequireTexture2D(texture, "MakeTexture2DArraySrvDesc");
    const auto resource = texture.GetDesc();
    const UINT count = ViewCount(firstSlice, slices, resource.DepthOrArraySize);
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    if (resource.SampleDesc.Count > 1) {
        if (mip || (levels != 1 && levels != UINT_MAX)) throw std::invalid_argument("MSAA views only support mip 0");
        view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
        view.Texture2DMSArray.FirstArraySlice = firstSlice;
        view.Texture2DMSArray.ArraySize = count;
        return view;
    }
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.FirstArraySlice = firstSlice;
    view.Texture2DArray.ArraySize = count;
    view.Texture2DArray.MostDetailedMip = mip;
    view.Texture2DArray.MipLevels = ViewCount(mip, levels, resource.MipLevels);
    return view;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC MakeTexture2DArrayUavDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT firstSlice, UINT slices, UINT mip) {
    RequireTexture2D(texture, "MakeTexture2DArrayUavDesc");
    const auto resource = texture.GetDesc();
    const UINT count = ViewCount(firstSlice, slices, resource.DepthOrArraySize);
    D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    if (resource.SampleDesc.Count > 1) throw std::invalid_argument("MSAA UAVs are unsupported");
    view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.FirstArraySlice = firstSlice;
    view.Texture2DArray.ArraySize = count;
    ViewCount(mip, 1, resource.MipLevels);
    view.Texture2DArray.MipSlice = mip;
    return view;
}

D3D12_RENDER_TARGET_VIEW_DESC MakeTexture2DArrayRtvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT firstSlice, UINT slices, UINT mip) {
    RequireTexture2D(texture, "MakeTexture2DArrayRtvDesc");
    const auto resource = texture.GetDesc();
    const UINT count = ViewCount(firstSlice, slices, resource.DepthOrArraySize);
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    if (resource.SampleDesc.Count > 1) {
        if (mip) throw std::invalid_argument("MSAA views only support mip 0");
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY;
        view.Texture2DMSArray.FirstArraySlice = firstSlice;
        view.Texture2DMSArray.ArraySize = count;
        return view;
    }
    view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.FirstArraySlice = firstSlice;
    view.Texture2DArray.ArraySize = count;
    ViewCount(mip, 1, resource.MipLevels);
    view.Texture2DArray.MipSlice = mip;
    return view;
}

D3D12_DEPTH_STENCIL_VIEW_DESC MakeTexture2DArrayDsvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT firstSlice, UINT slices, UINT mip) {
    RequireTexture2D(texture, "MakeTexture2DArrayDsvDesc");
    const auto resource = texture.GetDesc();
    const UINT count = ViewCount(firstSlice, slices, resource.DepthOrArraySize);
    D3D12_DEPTH_STENCIL_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    if (resource.SampleDesc.Count > 1) {
        if (mip) throw std::invalid_argument("MSAA views only support mip 0");
        view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY;
        view.Texture2DMSArray.FirstArraySlice = firstSlice;
        view.Texture2DMSArray.ArraySize = count;
        return view;
    }
    view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray.FirstArraySlice = firstSlice;
    view.Texture2DArray.ArraySize = count;
    ViewCount(mip, 1, resource.MipLevels);
    view.Texture2DArray.MipSlice = mip;
    return view;
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeTextureCubeSrvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT mip, UINT levels) {
    RequireTexture2D(texture, "MakeTextureCubeSrvDesc");
    const auto resource = texture.GetDesc();
    if (resource.Width != resource.Height || resource.SampleDesc.Count != 1 || resource.DepthOrArraySize < 6)
        throw std::invalid_argument("Cube views require six square, single-sample faces per cube");
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
    view.TextureCube.MostDetailedMip = mip;
    view.TextureCube.MipLevels = ViewCount(mip, levels, resource.MipLevels);
    return view;
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeTextureCubeArraySrvDesc(const D3D12Resource& texture, DXGI_FORMAT format, UINT firstCube, UINT cubeCount, UINT mip, UINT levels) {
    RequireTexture2D(texture, "MakeTextureCubeArraySrvDesc");
    const auto resource = texture.GetDesc();
    if (resource.Width != resource.Height || resource.SampleDesc.Count != 1 || resource.DepthOrArraySize < 6)
        throw std::invalid_argument("Cube views require six square, single-sample faces per cube");
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = ResolveFormat(texture, format);
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
    view.TextureCubeArray.MostDetailedMip = mip;
    view.TextureCubeArray.MipLevels = ViewCount(mip, levels, resource.MipLevels);
    view.TextureCubeArray.NumCubes = ViewCount(firstCube, cubeCount, resource.DepthOrArraySize / 6);
    view.TextureCubeArray.First2DArrayFace = firstCube * 6;
    return view;
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeDepthTexture2DSrvDesc(const D3D12Resource& texture, UINT mip, UINT levels, bool stencil) {
    RequireTexture2D(texture, "MakeDepthTexture2DSrvDesc");
    const auto resource = texture.GetDesc();
    const auto format = stencil ? GetStencilShaderResourceViewFormat(resource.Format)
                                : GetDepthShaderResourceViewFormat(resource.Format);
    if (!IsTypelessDepthTextureFormat(resource.Format) || format == DXGI_FORMAT_UNKNOWN ||
        (resource.Flags & D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE) || resource.DepthOrArraySize != 1)
        throw std::invalid_argument("Depth SRV requires a compatible typeless, shader-readable texture");
    if (resource.SampleDesc.Count != 1) throw std::invalid_argument("Expected single-sample Texture2D");
    auto view = MakeTexture2DSrvDesc(texture, format, mip, ViewCount(mip, levels, resource.MipLevels));
    view.Texture2D.PlaneSlice = stencil ? 1u : 0u;
    return view;
}

D3D12_SHADER_RESOURCE_VIEW_DESC MakeRawBufferSrvDesc(const D3D12Resource& buffer, UINT firstElement, UINT numElements) {
    RequireBuffer(buffer, "MakeRawBufferSrvDesc");
    if (UINT64(firstElement) + numElements > buffer.GetDesc().Width / 4)
        throw std::out_of_range("Raw buffer view exceeds the buffer size");
    auto view = MakeBufferSrvDesc(buffer, firstElement, numElements, 0, DXGI_FORMAT_R32_TYPELESS);
    view.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    return view;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC MakeRawBufferUavDesc(const D3D12Resource& buffer, UINT firstElement, UINT numElements) {
    RequireBuffer(buffer, "MakeRawBufferUavDesc");
    if (UINT64(firstElement) + numElements > buffer.GetDesc().Width / 4)
        throw std::out_of_range("Raw buffer view exceeds the buffer size");
    auto view = MakeBufferUavDesc(buffer, firstElement, numElements, 0, DXGI_FORMAT_R32_TYPELESS);
    view.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
    return view;
}



} // namespace D3D12CoreLib
