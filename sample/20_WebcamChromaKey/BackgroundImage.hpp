#pragma once
#include "Camera.hpp"
#include "Keyer.hpp"
#include <wincodec.h>
#include <algorithm>

// Keep decoded BGR pixels in memory so changing camera resolution needs no
// file I/O and selecting a different file can fail without losing the old one.
class BackgroundImage {
public:
    void Load(const wchar_t* path) {
        using webcam::Check;
        using webcam::ComPtr;
        if (!factory_) Check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&factory_)), "Create WIC factory");
        ComPtr<IWICBitmapDecoder> decoder;
        Check(factory_->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad,
            &decoder), "Open background image");
        ComPtr<IWICBitmapFrameDecode> frame;
        Check(decoder->GetFrame(0, &frame), "Read background frame");
        ComPtr<IWICFormatConverter> converter;
        Check(factory_->CreateFormatConverter(&converter), "Create background converter");
        Check(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone,
            nullptr, 0, WICBitmapPaletteTypeCustom), "Convert background to BGR");
        ComPtr<IWICBitmap> decoded;
        Check(factory_->CreateBitmapFromSource(converter.Get(), WICBitmapCacheOnLoad, &decoded), "Decode background");
        source_ = std::move(decoded);
        scaled_ = {};
    }

    const CpuImage& Fit(UINT width, UINT height) {
        if (scaled_.width == width && scaled_.height == height) return scaled_;
        auto next = CreateCpuImage(width, height, DXGI_FORMAT_B8G8R8A8_UNORM);
        if (source_) {
            webcam::ComPtr<IWICBitmapScaler> scaler;
            webcam::Check(factory_->CreateBitmapScaler(&scaler), "Create background scaler");
            webcam::Check(scaler->Initialize(source_.Get(), width, height, WICBitmapInterpolationModeLinear),
                "Scale background to webcam frame");
            webcam::Check(scaler->CopyPixels(nullptr, next.planes[0].rowPitch,
                static_cast<UINT>(next.pixels.size()), next.pixels.data()), "Read scaled background");
        } else {
            std::fill(next.pixels.begin(), next.pixels.end(), 125);
        }
        for (size_t i = 3; i < next.pixels.size(); i += 4) next.pixels[i] = 255;
        scaled_ = std::move(next);
        return scaled_;
    }
private:
    webcam::ComPtr<IWICImagingFactory> factory_;
    webcam::ComPtr<IWICBitmap> source_;
    CpuImage scaled_;
};
