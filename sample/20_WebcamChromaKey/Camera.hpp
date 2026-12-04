#pragma once

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

namespace webcam {
using Microsoft::WRL::ComPtr;

inline void Check(HRESULT hr, const char* operation) {
    if (FAILED(hr)) {
        char message[200];
        std::snprintf(message, sizeof(message), "%s failed (HRESULT 0x%08lX)", operation, static_cast<unsigned long>(hr));
        throw std::runtime_error(message);
    }
}

struct CaptureResult {
    HRESULT status = S_OK;
    DWORD flags = 0;
    ComPtr<IMFSample> sample;
};

// Exactly one read is outstanding. The UI thread requests the next frame
// after taking this one, so slow rendering cannot grow a queue of samples.
class Callback final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFSourceReaderCallback> {
public:
    HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Callback() { if (ready) CloseHandle(ready); }

    STDMETHODIMP OnReadSample(HRESULT hr, DWORD, DWORD flags, LONGLONG, IMFSample* sample) override {
        std::lock_guard<std::mutex> lock(mutex_);
        result_.status = hr;
        result_.flags = flags;
        result_.sample = sample;
        SetEvent(ready);
        return S_OK;
    }
    STDMETHODIMP OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }
    STDMETHODIMP OnFlush(DWORD) override { return S_OK; }

    CaptureResult Take() {
        std::lock_guard<std::mutex> lock(mutex_);
        return std::move(result_);
    }
private:
    std::mutex mutex_;
    CaptureResult result_;
};

class Camera {
public:
    ~Camera() {
        if (source_) source_->Shutdown();
    }

    void Open(unsigned index) {
        ComPtr<IMFAttributes> attributes;
        Check(MFCreateAttributes(&attributes, 1), "Create camera attributes");
        Check(attributes->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),
              "Select video devices");
        IMFActivate** devices = nullptr;
        UINT32 count = 0;
        Check(MFEnumDeviceSources(attributes.Get(), &devices, &count), "Enumerate webcams");
        ComPtr<IMFActivate> selected;
        if (index < count) selected = devices[index];
        for (UINT32 i = 0; i < count; ++i) devices[i]->Release();
        CoTaskMemFree(devices);
        if (!selected) throw std::runtime_error("Webcam index unavailable. Detected devices: " + std::to_string(count));
        Check(selected->ActivateObject(IID_PPV_ARGS(&source_)), "Open webcam (check camera privacy settings)");

        callback_ = Microsoft::WRL::Make<Callback>();
        if (!callback_ || !callback_->ready) throw std::runtime_error("Cannot create webcam callback");
        ComPtr<IMFAttributes> options;
        Check(MFCreateAttributes(&options, 2), "Create reader options");
        Check(options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE), "Enable RGB conversion");
        Check(options->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, callback_.Get()), "Set webcam callback");
        Check(MFCreateSourceReaderFromMediaSource(source_.Get(), options.Get(), &reader_), "Create camera reader");
        ComPtr<IMFMediaType> rgb;
        Check(MFCreateMediaType(&rgb), "Create RGB media type");
        Check(rgb->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video), "Select video");
        Check(rgb->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32), "Select RGB32");
        Check(reader_->SetCurrentMediaType(stream, nullptr, rgb.Get()), "Negotiate RGB32");
        ReadFormat();
        Request();
    }

    HANDLE Ready() const { return callback_->ready; }

    void Request() {
        Check(reader_->ReadSample(stream, 0, nullptr, nullptr, nullptr, nullptr), "Request webcam frame");
    }

    // CpuImage is the helper's tightly packed, top-down BGRA input image.
    template<class CpuImage, class CreateImage>
    bool Receive(CpuImage& image, CreateImage createImage) {
        auto result = callback_->Take();
        Check(result.status, "Capture webcam frame");
        if (result.flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))
            throw std::runtime_error("Webcam stream ended or was disconnected");
        if (result.flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) ReadFormat();
        if (!result.sample) return false;
        if (image.width != width_ || image.height != height_) image = createImage(width_, height_);

        ComPtr<IMFMediaBuffer> buffer;
        Check(result.sample->ConvertToContiguousBuffer(&buffer), "Get webcam pixels");
        ComPtr<IMF2DBuffer> buffer2d;
        BYTE* top = nullptr;
        LONG pitch = 0;
        if (SUCCEEDED(buffer.As(&buffer2d))) {
            Check(buffer2d->Lock2D(&top, &pitch), "Lock 2D frame");
        } else {
            DWORD length = 0;
            Check(buffer->Lock(&top, nullptr, &length), "Lock frame");
            pitch = stride_;
            const auto absPitch = std::abs(static_cast<int64_t>(pitch));
            if (absPitch * (height_ - 1) + width_ * 4ULL > length) {
                buffer->Unlock();
                throw std::runtime_error("Incomplete RGB32 webcam frame");
            }
            if (pitch < 0) top += absPitch * (height_ - 1);
        }
        const size_t rowBytes = size_t(width_) * 4;
        const bool validPitch = std::abs(static_cast<int64_t>(pitch)) >= static_cast<int64_t>(rowBytes);
        if (validPitch) {
            for (UINT y = 0; y < height_; ++y) {
                auto* dst = image.pixels.data() + size_t(y) * image.planes[0].rowPitch;
                std::memcpy(dst, top + int64_t(y) * pitch, rowBytes);
                // MF RGB32 is BGRX. Its reserved byte is not foreground alpha.
                for (size_t offset = 3; offset < rowBytes; offset += 4) dst[offset] = 255;
            }
        }
        if (buffer2d) buffer2d->Unlock2D(); else buffer->Unlock();
        if (!validPitch) throw std::runtime_error("Invalid RGB32 webcam stride");
        return true;
    }

private:
    void ReadFormat() {
        ComPtr<IMFMediaType> type;
        Check(reader_->GetCurrentMediaType(stream, &type), "Get webcam format");
        GUID subtype{};
        Check(type->GetGUID(MF_MT_SUBTYPE, &subtype), "Get webcam subtype");
        if (subtype != MFVideoFormat_RGB32) throw std::runtime_error("Webcam output must be RGB32");
        Check(MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width_, &height_), "Get frame dimensions");
        if (!width_ || !height_ || width_ > 16384 || height_ > 16384)
            throw std::runtime_error("Unsupported webcam dimensions");
        UINT32 stride;
        if (SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) stride_ = static_cast<LONG>(stride);
        else Check(MFGetStrideForBitmapInfoHeader(subtype.Data1, width_, &stride_), "Get RGB32 stride");
    }

    static constexpr DWORD stream = MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    ComPtr<Callback> callback_;
    ComPtr<IMFMediaSource> source_;
    ComPtr<IMFSourceReader> reader_;
    UINT32 width_ = 0, height_ = 0;
    LONG stride_ = 0;
};
} // namespace webcam
