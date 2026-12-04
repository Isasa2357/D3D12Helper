#pragma once
#include "Camera.hpp"
#include "KeyMethods.hpp"
#include <wincodec.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>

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

inline std::string JsonString(std::string_view value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << '"';
    for (unsigned char ch : value) {
        if (ch == '"' || ch == '\\') out << '\\' << ch;
        else if (ch < 0x20) out << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << int(ch);
        else out << char(ch);
    }
    out << '"';
    return out.str();
}

inline std::string Parameters(const ChromaKeyDesc& settings, const KeyMethod& method, unsigned camera,
                              const CpuImage& original, const std::filesystem::path& background, bool cleanup) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(std::numeric_limits<float>::max_digits10);
    auto rgb = [&](const float* v) { out << '[' << v[0] << ", " << v[1] << ", " << v[2] << ']'; };
    out << "{\n  \"schema_version\": 1,\n  \"backend\": " << JsonString(keyBackend)
        << ",\n  \"camera_index\": " << camera << ",\n  \"width\": " << original.width
        << ",\n  \"height\": " << original.height << ",\n  \"method\": " << JsonString(method.id)
        << ",\n  \"parameters\": {" << JsonString(method.first.jsonName) << ": " << method.first.Position(settings.binary)
        << ", " << JsonString(method.second.jsonName) << ": " << method.second.Position(settings.binary) << "},"
        << "\n  \"screen_rgb_normalized\": ";
    rgb(settings.keyColor);
    out << ",\n  \"foreground_rgb_normalized\": [";
    for (int i = 0; i < 3; ++i) {
        if (i) out << ", ";
        rgb(settings.binary.foreground[i]);
    }
    const auto path = background.u8string();
    out << "],\n  \"remove_isolated_dots\": " << (cleanup ? "true" : "false")
        << ",\n  \"background_path\": " << (background.empty() ? "null" : JsonString(std::string(path.begin(), path.end())))
        << ",\n  \"fallback_background_rgb8\": [125, 125, 125],"
        << "\n  \"overwrite_mask\": {\"overwritten\": 255, \"preserved\": 0}\n}\n";
    return out.str();
}

inline std::filesystem::path Save(const CpuImage& original, const CpuImage& composite,
                                  const std::vector<BYTE>& overwriteMask, const std::string& parameters) {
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
        std::ofstream info;
        info.exceptions(std::ios::failbit | std::ios::badbit);
        info.open(folder / L"parameters.json", std::ios::binary);
        info << parameters;
        info.close();
    } catch (...) {
        std::error_code ignored;
        for (auto name : {L"original.png", L"composite.png", L"overwrite_mask.png", L"parameters.json"})
            fs::remove(folder / name, ignored);
        fs::remove(folder, ignored);
        throw;
    }
    return folder;
}
} // namespace capture
