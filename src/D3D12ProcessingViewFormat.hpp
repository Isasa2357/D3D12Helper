#pragma once
#include <D3D12Helper/D3D12Framework/D3D12Resource.hpp>
#include <D3D12Helper/D3D12Processing/D3D12ProcessingTypes.hpp>

namespace D3D12CoreLib::Processing {

inline DXGI_FORMAT ResolveRgbaViewFormat(DXGI_FORMAT requested, const D3D12Resource& resource) {
    const auto actual = resource.GetFormat();
    if (requested == DXGI_FORMAT_UNKNOWN || requested == actual) return actual;
    if ((actual == DXGI_FORMAT_R8G8B8A8_TYPELESS && requested == DXGI_FORMAT_R8G8B8A8_UNORM) ||
        (actual == DXGI_FORMAT_B8G8R8A8_TYPELESS && requested == DXGI_FORMAT_B8G8R8A8_UNORM) ||
        (actual == DXGI_FORMAT_R16G16B16A16_TYPELESS && requested == DXGI_FORMAT_R16G16B16A16_FLOAT))
        return requested;
    throw UnsupportedFormatError("Incompatible RGBA resource and view formats");
}

} // namespace D3D12CoreLib::Processing
