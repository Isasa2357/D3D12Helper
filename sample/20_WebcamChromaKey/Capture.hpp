#pragma once
#include "Camera.hpp"
#include "Keyer.hpp"
#include <wincodec.h>
#include <filesystem>

namespace capture {

inline void WritePng(IWICImagingFactory* factory, const std::filesystem::path& path,
                     UINT width, UINT height, WICPixelFormatGUID format, UINT stride,
                     const BYTE* pixels, UINT size) {
    using webcam::Check;
    using webcam::ComPtr;
    ComPtr<IWICStream> stream;
    Check(factory->CreateStream(&stream), "Create PNG stream");
    Check(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE), "Open PNG output");
    ComPtr<IWICBitmapEncoder> encoder;
    Check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder), "Create PNG encoder");
    Check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache), "Initialize PNG encoder");
    ComPtr<IWICBitmapFrameEncode> frame;
    Check(encoder->CreateNewFrame(&frame, nullptr), "Create PNG frame");
    Check(frame->Initialize(nullptr), "Initialize PNG frame");
    Check(frame->SetSize(width, height), "Set PNG size");
    auto negotiated = format;
    Check(frame->SetPixelFormat(&negotiated), "Set PNG pixel format");
    if (negotiated != format) throw std::runtime_error("PNG encoder does not support the requested pixel format");
    Check(frame->WritePixels(height, stride, size, const_cast<BYTE*>(pixels)), "Write PNG pixels");
    Check(frame->Commit(), "Finish PNG frame");
    Check(encoder->Commit(), "Finish PNG file");
}

inline std::filesystem::path Save(const CpuImage& original, const CpuImage& composite,
                                  const std::vector<BYTE>& overwriteMask) {
    namespace fs = std::filesystem;
    webcam::ComPtr<IWICImagingFactory> factory;
    webcam::Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "Create capture encoder");
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t stamp[48];
    swprintf_s(stamp, L"%04u%02u%02u-%02u%02u%02u-%03u", time.wYear, time.wMonth, time.wDay,
        time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
    const fs::path root = fs::absolute(L"captures");
    fs::create_directories(root);
    fs::path folder = root / stamp;
    for (unsigned suffix = 1; !fs::create_directory(folder); ++suffix)
        folder = root / (std::wstring(stamp) + L"-" + std::to_wstring(suffix));
    try {
        auto writeColor = [&](const wchar_t* name, const CpuImage& image) {
            WritePng(factory.Get(), folder / name, image.width, image.height, GUID_WICPixelFormat32bppBGRA,
                image.planes[0].rowPitch, image.pixels.data(), static_cast<UINT>(image.pixels.size()));
        };
        writeColor(L"original.png", original);
        writeColor(L"composite.png", composite);
        WritePng(factory.Get(), folder / L"overwrite_mask.png", original.width, original.height,
            GUID_WICPixelFormat8bppGray, original.width, overwriteMask.data(), static_cast<UINT>(overwriteMask.size()));
    } catch (...) {
        std::error_code ignored;
        for (auto name : {L"original.png", L"composite.png", L"overwrite_mask.png"})
            fs::remove(folder / name, ignored);
        fs::remove(folder, ignored);
        throw;
    }
    return folder;
}
} // namespace capture
