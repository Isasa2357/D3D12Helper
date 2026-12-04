#include "TestCommon.hpp"

#include <D3D12Helper/D3D12Presentation/D3D12Presentation.hpp>
#include <D3D12Helper/D3D12Gpu/D3D12Gpu.hpp>

#include <cmath>
#include <cstdint>
#include <memory>
#include <type_traits>

using namespace D3D12CoreLib;

namespace {
void NearByte(uint8_t a, uint8_t b, int t) {
    if (std::abs(static_cast<int>(a) - static_cast<int>(b)) > t) TEST_FAIL("byte mismatch");
}
}

TEST(Presentation, RenderTargetClearReadback) {
    REQUIRE_CORE(core);

    D3D12RenderTargetDesc desc;
    desc.width = 4;
    desc.height = 3;
    desc.colorFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.clearColor[0] = 0.25f;
    desc.clearColor[1] = 0.50f;
    desc.clearColor[2] = 0.75f;
    desc.clearColor[3] = 1.00f;

    auto rt = CreateRenderTarget(*core, desc);
    CHECK(rt.IsValid());
    CHECK_EQ(rt.Width(), 4u);
    CHECK_EQ(rt.Height(), 3u);
    CHECK(rt.Rtv().ptr != 0);

    auto ctx = core->CreateDirectContext();
    ctx.Reset();
    rt.SetViewportAndScissor(ctx.GetCommandList());
    rt.Bind(ctx.GetCommandList());
    rt.Clear(ctx.GetCommandList());
    ctx.Close();

    ID3D12CommandList* lists[] = { ctx.GetCommandList() };
    core->DirectQueue().ExecuteCommandLists(1, lists);
    core->DirectQueue().WaitIdle();

    auto image = ReadbackTexture2DToCpuImage(*core, rt.ColorResource());
    const auto& p = image.planes[0];
    const uint8_t* px = image.pixels.data() + p.offsetBytes;
    NearByte(px[0], 64, 2);
    NearByte(px[1], 128, 2);
    NearByte(px[2], 191, 2);
    NearByte(px[3], 255, 1);
}

TEST(Presentation, RenderTargetValidation) {
    REQUIRE_CORE(core);
    D3D12RenderTargetDesc desc;
    desc.width = 0;
    desc.height = 4;
    CHECK_THROWS(CreateRenderTarget(*core, desc));
    desc.width = 4;
    desc.colorFormat = DXGI_FORMAT_UNKNOWN;
    CHECK_THROWS(CreateRenderTarget(*core, desc));
    desc.colorFormat = DXGI_FORMAT_D32_FLOAT;
    CHECK_THROWS(CreateRenderTarget(*core, desc));
}

TEST(Presentation, RenderTargetDepthCreation) {
    REQUIRE_CORE(core);
    D3D12RenderTargetDesc desc;
    desc.width = 2;
    desc.height = 2;
    desc.colorFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.depthFormat = DXGI_FORMAT_D32_FLOAT;
    auto rt = CreateRenderTarget(*core, desc);
    CHECK(rt.IsValid());
    CHECK(rt.DepthResource().Get() != nullptr);
    CHECK(rt.Dsv().ptr != 0);
}

TEST(Presentation, SwapChainDepthFollowsResize) {
    REQUIRE_CORE(core);
    const std::unique_ptr<std::remove_pointer_t<HWND>, decltype(&DestroyWindow)> window(
        CreateWindowExW(0, L"STATIC", L"SwapChainDepth", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64,
                        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr), &DestroyWindow);
    if (!window) TEST_SKIP("no window available for swap-chain creation");

    D3D12SwapChainDesc desc{};
    desc.hwnd = window.get();
    desc.width = desc.height = 32;
    desc.createDepthStencil = true;
    desc.depthFormat = DXGI_FORMAT_D32_FLOAT;
    auto chain = CreateSwapChain(*core, desc);
    CHECK(chain.DepthTexture().Get() != nullptr);
    CHECK_EQ(chain.DepthTexture().GetDesc().Width, 32u);
    chain.Resize(24, 16);
    CHECK(chain.Dsv().ptr != 0);
    CHECK_EQ(chain.DepthTexture().GetDesc().Width, 24u);
    CHECK_EQ(chain.DepthTexture().GetDesc().Height, 16u);
    CHECK_EQ(chain.DepthTexture().GetFormat(), desc.depthFormat);

    auto ctx = core->CreateDirectContext();
    ctx.Reset();
    chain.TransitionCurrent(ctx.GetCommandList(), D3D12_RESOURCE_STATE_RENDER_TARGET);
    chain.BindCurrent(ctx.GetCommandList());
    chain.ClearCurrent(ctx.GetCommandList());
    chain.TransitionCurrent(ctx.GetCommandList(), D3D12_RESOURCE_STATE_PRESENT);
    ctx.Close();
    ID3D12CommandList* lists[] = { ctx.GetCommandList() };
    core->DirectQueue().ExecuteCommandLists(1, lists);
    core->DirectQueue().WaitIdle();
}
