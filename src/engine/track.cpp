// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <miniaudio.h>

#include "engine/track.h"

#include <cstring>
#include <mutex>

namespace fdj {

namespace {

void ensureMfStartup() {
    static std::once_flag flag;
    std::call_once(flag, []() { MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET); });
}

std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), int(s.size()), nullptr, 0);
    if (len <= 0) {
        // Fallback: ANSI codepage (e.g. paths from GetOpenFileNameA / std::filesystem::string())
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

std::unique_ptr<Track> loadTrackMediaFoundation(const std::string& path, unsigned targetSampleRate) {
    ensureMfStartup();
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool needUninit = SUCCEEDED(hrCom);

    std::unique_ptr<Track> result;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* partial = nullptr;
    IMFMediaType* actual = nullptr;
    UINT32 ch = 2, sr = targetSampleRate;

    std::wstring wpath = utf8ToWide(path);
    HRESULT hr = MFCreateSourceReaderFromURL(wpath.c_str(), nullptr, &reader);
    if (FAILED(hr) || !reader) goto done;

    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

    hr = MFCreateMediaType(&partial);
    if (FAILED(hr)) goto done;
    partial->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    partial->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    partial->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
    partial->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, targetSampleRate);
    partial->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
    partial->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 8);
    partial->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, targetSampleRate * 8);

    hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partial);
    if (FAILED(hr)) {
        // Retry letting MF pick rate/channels, then we'll read actual type
        partial->DeleteItem(MF_MT_AUDIO_SAMPLES_PER_SECOND);
        partial->DeleteItem(MF_MT_AUDIO_NUM_CHANNELS);
        partial->DeleteItem(MF_MT_AUDIO_BLOCK_ALIGNMENT);
        partial->DeleteItem(MF_MT_AUDIO_AVG_BYTES_PER_SECOND);
        hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partial);
        if (FAILED(hr)) goto done;
    }

    hr = reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual);
    if (FAILED(hr)) goto done;

    actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
    if (ch == 0 || sr == 0) goto done;

    {
        std::vector<float> raw;
        raw.reserve(size_t(sr) * 2 * 60);
        for (;;) {
            DWORD flags = 0;
            IMFSample* sample = nullptr;
            hr = reader->ReadSample(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample);
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) {
                if (sample) sample->Release();
                break;
            }
            if (sample) {
                IMFMediaBuffer* buf = nullptr;
                if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)) && buf) {
                    BYTE* data = nullptr;
                    DWORD bytes = 0;
                    if (SUCCEEDED(buf->Lock(&data, nullptr, &bytes)) && data && bytes > 0) {
                        const float* f = reinterpret_cast<const float*>(data);
                        size_t frames = bytes / (sizeof(float) * ch);
                        size_t oldSz = raw.size();
                        raw.resize(oldSz + frames * 2);
                        float* dst = raw.data() + oldSz;
                        if (ch == 2) {
                            std::memcpy(dst, f, frames * 2 * sizeof(float));
                        } else if (ch == 1) {
                            for (size_t i = 0; i < frames; ++i) { dst[2*i] = f[i]; dst[2*i+1] = f[i]; }
                        } else {
                            for (size_t i = 0; i < frames; ++i) { dst[2*i] = f[i*ch]; dst[2*i+1] = f[i*ch+1]; }
                        }
                        buf->Unlock();
                    }
                    buf->Release();
                }
                sample->Release();
            }
        }

        if (!raw.empty()) {
            auto track = std::make_unique<Track>();
            track->path = path;
            track->sampleRate = targetSampleRate;
            if (sr == targetSampleRate) {
                track->samples = std::move(raw);
            } else {
                // Linear resample to targetSampleRate
                size_t inFrames = raw.size() / 2;
                size_t outFrames = size_t(double(inFrames) * double(targetSampleRate) / double(sr));
                track->samples.resize(outFrames * 2);
                double step = double(sr) / double(targetSampleRate);
                for (size_t i = 0; i < outFrames; ++i) {
                    double p = i * step;
                    size_t i0 = size_t(p);
                    size_t i1 = i0 + 1 < inFrames ? i0 + 1 : inFrames - 1;
                    float frac = float(p - double(i0));
                    track->samples[2*i]   = raw[2*i0]   + (raw[2*i1]   - raw[2*i0])   * frac;
                    track->samples[2*i+1] = raw[2*i0+1] + (raw[2*i1+1] - raw[2*i0+1]) * frac;
                }
            }
            result = std::move(track);
        }
    }

done:
    if (actual) actual->Release();
    if (partial) partial->Release();
    if (reader) reader->Release();
    if (needUninit) CoUninitialize();
    return result;
}

} // namespace

std::unique_ptr<Track> loadTrack(const std::string& path, unsigned targetSampleRate) {
    // Fast path: miniaudio for WAV / MP3 / FLAC
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, targetSampleRate);
    ma_decoder dec;
    if (ma_decoder_init_file(path.c_str(), &cfg, &dec) == MA_SUCCESS) {
        auto track = std::make_unique<Track>();
        track->path = path;
        track->sampleRate = targetSampleRate;

        constexpr ma_uint64 chunk = 65536;
        std::vector<float> buf(chunk * 2);
        for (;;) {
            ma_uint64 read = 0;
            ma_result r = ma_decoder_read_pcm_frames(&dec, buf.data(), chunk, &read);
            track->samples.insert(track->samples.end(), buf.begin(), buf.begin() + read * 2);
            if (r != MA_SUCCESS || read < chunk) break;
        }
        ma_decoder_uninit(&dec);
        if (!track->samples.empty()) return track;
    }

    // Fallback: Windows Media Foundation for MP4, M4A, AAC, MOV, WMV, etc.
    return loadTrackMediaFoundation(path, targetSampleRate);
}

} // namespace fdj
