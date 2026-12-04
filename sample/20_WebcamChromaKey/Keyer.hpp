#pragma once
#include <D3D12Helper/D3D12Gpu/D3D12TextureTransfer.hpp>
#include <D3D12Helper/D3D12Processing/D3D12Processing.hpp>
#include <filesystem>

using namespace D3D12CoreLib;
using namespace D3D12CoreLib::Processing;
using CpuImage = D3D12CpuImage;

inline constexpr char keyBackend[] = "D3D12";

class Keyer {
public:
    Keyer() {
        D3D12CoreConfig config;
        config.enableDebugLayer = false;
        config.enableInfoQueue = false;
        config.allowWarpAdapter = true;
        core_ = D3D12Core::CreateShared(config);
        wchar_t executable[32768];
        DWORD length = GetModuleFileNameW(nullptr, executable, _countof(executable));
        if (!length || length == _countof(executable)) throw std::runtime_error("Cannot locate shader assets");
        const auto shaders = std::filesystem::path(executable).parent_path() / "D3D12Helper/shaders/D3D12Processing";
        views_.Initialize(core_->GetDevice(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2, true);
        processing_.Initialize(*core_, &views_, nullptr, shaders);
        key_.Initialize(processing_);
    }

    CpuImage Run(const CpuImage& input, const ChromaKeyDesc& settings) {
        if (input.width != width_ || input.height != height_) {
            source_ = CreateTexture2DFromCpuImage(*core_, input);
            output_ = key_.CreateOutputTexture(*core_, input.width, input.height, DXGI_FORMAT_R8G8B8A8_UNORM);
            width_ = input.width;
            height_ = input.height;
        } else {
            UpdateTexture2DFromCpuImage(*core_, source_, input);
        }
        // The previous frame's synchronous readback completed on this same direct queue.
        views_.Reset();
        auto commands = core_->CreateDirectContext();
        commands.Reset();
        key_.RecordChromaKey(commands, source_, output_, settings);
        commands.Close();
        ID3D12CommandList* lists[] = {commands.GetCommandList()};
        core_->DirectQueue().ExecuteCommandLists(1, lists);
        return ReadbackTexture2DToCpuImage(*core_, output_);
    }

private:
    std::shared_ptr<D3D12Core> core_;
    D3D12DescriptorAllocator views_;
    D3D12ProcessingContext processing_;
    D3D12ChromaKeyProcessor key_;
    D3D12Resource source_, output_;
    UINT width_ = 0, height_ = 0;
};
