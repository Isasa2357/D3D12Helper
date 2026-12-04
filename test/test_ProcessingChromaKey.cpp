#include "TestCommon.hpp"
#include <D3D12Helper/D3D12Gpu/D3D12TextureTransfer.hpp>
#include <D3D12Helper/D3D12Processing/D3D12Processing.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using namespace D3D12CoreLib;
using namespace D3D12CoreLib::Processing;

namespace {
constexpr auto rgba = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto bgra = DXGI_FORMAT_B8G8R8A8_UNORM;

struct Fixture {
    D3D12Core& core;
    D3D12DescriptorAllocator views, samplers;
    D3D12ProcessingContext processing;
    D3D12ChromaKeyProcessor key;

    explicit Fixture(D3D12Core& device) : core(device) {
        views.Initialize(core.GetDevice(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 64, true);
        samplers.Initialize(core.GetDevice(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 4, true);
        processing.Initialize(core, &views, &samplers);
        key.Initialize(processing);
    }

    D3D12Resource Upload(UINT width, UINT height, DXGI_FORMAT format, const std::vector<uint8_t>& pixels) {
        auto image = CreateCpuImage(width, height, format);
        CHECK_EQ(image.pixels.size(), pixels.size());
        image.pixels = pixels;
        return CreateTexture2DFromCpuImage(core, image);
    }

    void Submit(D3D12CommandContext& cmd) {
        cmd.Close();
        ID3D12CommandList* lists[] = { cmd.GetCommandList() };
        core.DirectQueue().ExecuteCommandLists(1, lists);
        core.DirectQueue().WaitIdle();
    }

    void Run(D3D12Resource& src, D3D12Resource& dst, const ChromaKeyDesc& desc, bool borrowed = false) {
        auto cmd = core.CreateDirectContext();
        cmd.Reset();
        if (borrowed) {
            D3D12ProcessingStateDesc states{};
            states.useExplicitStates = true;
            states.srcBefore = states.srcAfter = src.GetState();
            states.dstBefore = states.dstAfter = dst.GetState();
            key.RecordChromaKeyView(cmd, D3D12ResourceView(src), D3D12ResourceView(dst), desc, states);
        } else {
            key.RecordChromaKey(cmd, src, dst, desc);
        }
        Submit(cmd);
    }

    void ApplyMatte(D3D12Resource& src, D3D12Resource& matte, D3D12Resource& dst) {
        D3D12MaskProcessor mask;
        mask.Initialize(processing);
        auto cmd = core.CreateDirectContext();
        cmd.Reset();
        MaskApplyDesc desc{};
        desc.mode = MaskApplyMode::ApplyAlpha;
        mask.RecordApplyMask(cmd, src, matte, dst, desc);
        Submit(cmd);
    }
};

void CheckPixels(const std::vector<uint8_t>& actual, const std::vector<uint8_t>& expected, int tolerance = 0) {
    CHECK_EQ(actual.size(), expected.size());
    for (size_t i = 0; i < expected.size(); ++i) {
        if (std::abs(int(actual[i]) - int(expected[i])) > tolerance) {
            throw std::runtime_error("Pixel byte " + std::to_string(i) + ": expected " +
                std::to_string(expected[i]) + ", got " + std::to_string(actual[i]));
        }
    }
}
} // namespace

TEST(ProcessingChromaKey, StraightAlphaAndContinuousMatte) {
    REQUIRE_CORE(core);
    Fixture f(*core);
    auto src = f.Upload(4, 1, rgba, {0,255,0,255, 255,0,0,73, 0,128,0,128, 0,191,0,0});
    auto dst = f.key.CreateOutputTexture(*core, 4, 1, rgba);
    auto matte = f.key.CreateOutputTexture(*core, 4, 1, rgba);
    ChromaKeyDesc desc{};
    desc.tolerance = 0;
    // Green-to-black chroma distance. Half-bright green falls near the midpoint,
    // three-quarter green near one quarter (smoothstep gives ~40/255, not 64/255).
    desc.softness = std::hypot(0.7152f / 1.8556f, 0.7152f / 1.5748f);
    f.Run(src, dst, desc);
    const auto direct = ReadbackTexture2DToCpuImage(*core, dst).pixels;
    CheckPixels(direct, {0,255,0,0, 255,0,0,73, 0,128,0,64, 0,191,0,0}, 1);
    desc.outputMode = ChromaKeyOutputMode::Matte;
    f.Run(src, matte, desc, true);
    CheckPixels(ReadbackTexture2DToCpuImage(*core, matte).pixels,
        {0,0,0,0, 255,255,255,255, 127,127,127,127, 40,40,40,40}, 1);
    f.ApplyMatte(src, matte, dst);
    CheckPixels(ReadbackTexture2DToCpuImage(*core, dst).pixels, direct, 1);
}

TEST(ProcessingChromaKey, DefaultToleranceAndSoftness) {
    REQUIRE_CORE(core);
    Fixture f(*core);
    auto src = f.Upload(3, 1, rgba, {0,230,0,255, 0,192,0,255, 0,0,0,255});
    auto dst = f.key.CreateOutputTexture(*core, 3, 1, rgba);
    f.Run(src, dst, {});
    // Green levels 230 and 192 lie inside the tolerance and transition band respectively.
    CheckPixels(ReadbackTexture2DToCpuImage(*core, dst).pixels,
        {0,230,0,0, 0,192,0,117, 0,0,0,255}, 1);
}

TEST(ProcessingChromaKey, BgraInputHardKeyAndOffsetRectangles) {
    REQUIRE_CORE(core);
    Fixture f(*core);
    // BGRA bytes for white, red and blue. With a red key, only red disappears.
    auto src = f.Upload(3, 1, bgra, {255,255,255,255, 0,0,255,201, 255,0,0,91});
    auto dst = f.key.CreateOutputTexture(*core, 3, 2, rgba);
    auto initial = CreateCpuImage(3, 2, rgba);
    initial.pixels.assign(24, 42);
    UpdateTexture2DFromCpuImage(*core, dst, initial);
    ChromaKeyDesc desc{};
    desc.keyColor[0] = 1;
    desc.keyColor[1] = 0;
    desc.softness = desc.tolerance = 0;
    desc.srcRect = {1, 0, 2, 1};
    desc.dstRect = {1, 1, 2, 1};
    f.Run(src, dst, desc, true);
    auto expected = initial.pixels;
    expected.resize(16);
    expected.insert(expected.end(), {255,0,0,0, 0,0,255,91});
    CheckPixels(ReadbackTexture2DToCpuImage(*core, dst).pixels, expected);
    if (f.processing.SupportsBgra8Uav()) {
        auto bgraDst = f.key.CreateOutputTexture(*core, 3, 1, bgra);
        desc.srcRect = desc.dstRect = {};
        f.Run(src, bgraDst, desc);
        CheckPixels(ReadbackTexture2DToCpuImage(*core, bgraDst).pixels,
            {255,255,255,255, 0,0,255,0, 255,0,0,91});
    }
}

TEST(ProcessingChromaKey, HueDominanceKeepsNeutralForegroundAcrossLightingChanges) {
    REQUIRE_CORE(core);
    Fixture f(*core);
    // Two muted greens, gray, white, black, tinted gray, skin tone, cyan-green.
    auto src = f.Upload(8, 1, rgba, {105,145,100,255, 80,110,80,255, 128,128,128,255, 255,255,255,255,
        0,0,0,255, 180,190,180,255, 175,125,110,255, 0,255,170,255});
    auto dst = f.key.CreateOutputTexture(*core, 8, 1, rgba);
    ChromaKeyDesc desc{};
    desc.softness = 0;
    auto checkMatte = [&](float tolerance, const std::vector<uint8_t>& expected) {
        if (desc.outputMode == ChromaKeyOutputMode::BinaryMatte) desc.binary.hueDegrees = tolerance;
        else desc.tolerance = tolerance;
        f.Run(src, dst, desc);
        std::vector<uint8_t> pixels;
        for (auto value : expected) pixels.insert(pixels.end(), 4, value);
        CheckPixels(ReadbackTexture2DToCpuImage(*core, dst).pixels, pixels);
    };
    desc.outputMode = ChromaKeyOutputMode::Matte;
    checkMatte(0.4f, {255,255,255,255,255,255,255,0});
    checkMatte(0.7f, {0,0,0,0,0,0,0,0});

    desc.outputMode = ChromaKeyOutputMode::BinaryMatte;
    checkMatte(20, {0,255,255,255,255,255,255,255});
    checkMatte(40, {0,255,255,255,255,255,255,0});
    desc.binary.hueDegrees = 181;
    CHECK_THROWS(f.Run(src, dst, desc));
}

TEST(ProcessingChromaKey, RejectsInvalidSettingsAndResources) {
    REQUIRE_CORE(core);
    Fixture f(*core);
    auto src = f.Upload(1, 1, rgba, {0,255,0,255});
    auto dst = f.key.CreateOutputTexture(*core, 1, 1, rgba);
    ChromaKeyDesc desc{};
    CHECK_THROWS(f.Run(src, src, desc));
    desc.softness = -1;
    CHECK_THROWS(f.Run(src, dst, desc));
    desc = {}; desc.tolerance = std::numeric_limits<float>::quiet_NaN();
    CHECK_THROWS(f.Run(src, dst, desc));
    desc = {}; desc.keyColor[0] = 1.5f;
    CHECK_THROWS(f.Run(src, dst, desc));
    desc = {}; desc.dstRect = {1,0,1,1};
    CHECK_THROWS(f.Run(src, dst, desc));
    desc = {}; desc.srcFormat = bgra;
    CHECK_THROWS(f.Run(src, dst, desc));
    desc = {}; desc.outputMode = static_cast<ChromaKeyOutputMode>(99);
    CHECK_THROWS(f.Run(src, dst, desc));
    auto cmd = core->CreateDirectContext();
    cmd.Reset();
    CHECK_THROWS(f.key.RecordChromaKeyView(cmd, D3D12ResourceView(src), D3D12ResourceView(dst), {}, {}));
}
