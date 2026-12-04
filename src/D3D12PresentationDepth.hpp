#pragma once
#include <D3D12Helper/D3D12Presentation/D3D12RenderTarget.hpp>

namespace D3D12CoreLib {
D3D12Resource CreatePresentationDepthTarget(D3D12Core& core, UINT width, UINT height,
    DXGI_FORMAT format, float clearDepth, UINT8 clearStencil);
}
