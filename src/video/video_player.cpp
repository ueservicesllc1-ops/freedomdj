// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include "video/video_player.h"

#include <windows.h>
#include <d3d11.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <propvarutil.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace fdj {

namespace {

void ensureMfVideo() {
    static std::once_flag flag;
    std::call_once(flag, []() { MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET); });
}

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (len <= 0) {
        len = MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), nullptr, 0);
        if (len <= 0) return {};
        std::wstring out(len, L'\0');
        MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), out.data(), len);
        return out;
    }
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), out.data(), len);
    return out;
}

} // namespace

VideoPlayer::~VideoPlayer() {
    close();
    releaseGpu();
}

void VideoPlayer::releaseGpu() {
    if (srv_) { srv_->Release(); srv_ = nullptr; }
    if (tex_) { tex_->Release(); tex_ = nullptr; }
    texW_ = texH_ = 0;
}

void VideoPlayer::open(const std::string& path) {
    close();
    stop_.store(false);
    targetSec_.store(0.0);
    worker_ = std::thread(&VideoPlayer::decodeLoop, this, path);
}

void VideoPlayer::close() {
    stop_.store(true);
    if (worker_.joinable()) worker_.join();
    hasVideo_.store(false);
    width_.store(0);
    height_.store(0);
    std::lock_guard<std::mutex> lk(frameMtx_);
    frameBgra_.clear();
    frameW_ = frameH_ = 0;
    frameGen_++;
}

void VideoPlayer::decodeLoop(std::string path) {
    ensureMfVideo();
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool uninit = SUCCEEDED(hrCom);

    IMFAttributes* attrs = nullptr;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* partial = nullptr;
    IMFMediaType* actual = nullptr;
    UINT32 w = 0, h = 0, strideAttr = 0;
    LONG defaultStride = 0;
    std::wstring wpath = toWide(path);

    if (FAILED(MFCreateAttributes(&attrs, 1))) goto done;
    attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

    if (FAILED(MFCreateSourceReaderFromURL(wpath.c_str(), attrs, &reader)) || !reader) goto done;

    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE))) goto done;

    if (FAILED(MFCreateMediaType(&partial))) goto done;
    partial->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    partial->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, partial))) goto done;

    if (FAILED(reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actual))) goto done;

    if (FAILED(MFGetAttributeSize(actual, MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0) goto done;

    defaultStride = LONG(w * 4);
    if (SUCCEEDED(actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &strideAttr))) {
        defaultStride = static_cast<LONG>(strideAttr);
    }

    width_.store(int(w));
    height_.store(int(h));
    hasVideo_.store(true);

    {
        double decodedSec = -10.0;
        std::vector<uint8_t> scratch(size_t(w) * size_t(h) * 4);

        auto copySample = [&](IMFSample* sample) {
            IMFMediaBuffer* buf = nullptr;
            if (FAILED(sample->ConvertToContiguousBuffer(&buf)) || !buf) return;
            BYTE* data = nullptr;
            DWORD bytes = 0;
            if (SUCCEEDED(buf->Lock(&data, nullptr, &bytes)) && data) {
                int absStride = std::abs(defaultStride);
                if (absStride < int(w * 4)) absStride = int(w * 4);
                bool flip = (defaultStride < 0);
                if (DWORD(absStride) * h <= bytes) {
                    for (UINT32 y = 0; y < h; ++y) {
                        const BYTE* srcRow = data + (flip ? (h - 1 - y) : y) * absStride;
                        uint8_t* dstRow = scratch.data() + y * w * 4;
                        std::memcpy(dstRow, srcRow, w * 4);
                        // Ensure alpha = 255 (RGB32 leaves top byte undefined/0)
                        for (UINT32 x = 0; x < w; ++x) dstRow[x * 4 + 3] = 255;
                    }
                    std::lock_guard<std::mutex> lk(frameMtx_);
                    frameBgra_.swap(scratch);
                    scratch.resize(size_t(w) * size_t(h) * 4);
                    frameW_ = int(w);
                    frameH_ = int(h);
                    frameGen_++;
                }
                buf->Unlock();
            }
            buf->Release();
        };

        while (!stop_.load()) {
            double target = targetSec_.load();
            if (target < 0.0) target = 0.0;

            // If we already have a frame close to target (within 1/35s), sleep briefly
            if (decodedSec >= 0.0 && std::fabs(target - decodedSec) < 0.025) {
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
                continue;
            }

            // Seek if target jumped backward or far forward (> 0.6s)
            if (decodedSec < 0.0 || target < decodedSec - 0.05 || target > decodedSec + 0.65) {
                PROPVARIANT var;
                PropVariantInit(&var);
                var.vt = VT_I8;
                var.hVal.QuadPart = LONGLONG(target * 10000000.0); // 100-ns units
                reader->SetCurrentPosition(GUID_NULL, var);
                PropVariantClear(&var);
                decodedSec = -1.0;
            }

            // Read frames until we reach target (cap burst so we stay responsive to stop/seek)
            IMFSample* lastSample = nullptr;
            double lastTs = decodedSec;
            for (int step = 0; step < 30 && !stop_.load(); ++step) {
                DWORD flags = 0;
                LONGLONG ts = 0;
                IMFSample* sample = nullptr;
                HRESULT hr = reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &ts, &sample);
                if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    if (sample) sample->Release();
                    break;
                }
                if (sample) {
                    if (lastSample) lastSample->Release();
                    lastSample = sample;
                    lastTs = double(ts) / 10000000.0;
                    if (lastTs >= target - 0.015) break;
                }
            }
            if (lastSample) {
                copySample(lastSample);
                lastSample->Release();
                decodedSec = lastTs;
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
        }
    }

done:
    if (actual) actual->Release();
    if (partial) partial->Release();
    if (reader) reader->Release();
    if (attrs) attrs->Release();
    if (uninit) CoUninitialize();
}

ID3D11ShaderResourceView* VideoPlayer::updateAndGetTexture(ID3D11Device* dev, ID3D11DeviceContext* ctx) {
    if (!hasVideo_.load() || !dev || !ctx) return nullptr;

    std::lock_guard<std::mutex> lk(frameMtx_);
    if (frameW_ <= 0 || frameH_ <= 0 || frameBgra_.empty()) return srv_;
    if (frameGen_ == uploadedGen_ && srv_) return srv_;

    if (texW_ != frameW_ || texH_ != frameH_ || !tex_) {
        releaseGpu();
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = UINT(frameW_);
        desc.Height = UINT(frameH_);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DYNAMIC;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        if (FAILED(dev->CreateTexture2D(&desc, nullptr, &tex_))) return nullptr;
        if (FAILED(dev->CreateShaderResourceView(tex_, nullptr, &srv_))) { releaseGpu(); return nullptr; }
        texW_ = frameW_;
        texH_ = frameH_;
    }

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (SUCCEEDED(ctx->Map(tex_, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        const size_t rowBytes = size_t(frameW_) * 4;
        for (int y = 0; y < frameH_; ++y) {
            std::memcpy(static_cast<uint8_t*>(mapped.pData) + y * mapped.RowPitch,
                        frameBgra_.data() + y * rowBytes, rowBytes);
        }
        ctx->Unmap(tex_, 0);
        uploadedGen_ = frameGen_;
    }
    return srv_;
}

} // namespace fdj
