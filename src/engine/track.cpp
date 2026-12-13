// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include <miniaudio.h>

#include "engine/track.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace fdj {

namespace {

void ensureMfStartup() {
    static std::once_flag flag;
    std::call_once(flag, []() { MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET); });
}

// Properly distinguish valid UTF-8 vs Windows-1252/ACP (Spanish accents like ó, á, ñ).
std::wstring pathToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.c_str(), int(s.size()), nullptr, 0);
    UINT cp = CP_UTF8;
    if (len <= 0) {
        cp = CP_ACP;
        len = MultiByteToWideChar(CP_ACP, 0, s.c_str(), int(s.size()), nullptr, 0);
        if (len <= 0) return {};
    }
    std::wstring out(len, L'\0');
    MultiByteToWideChar(cp, (cp == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0), s.c_str(), int(s.size()), out.data(), len);
    return out;
}

bool isMp4Like(const std::string& path) {
    auto dot = path.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = path.substr(dot);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    return ext == ".mp4" || ext == ".m4a" || ext == ".m4v" || ext == ".mov" ||
           ext == ".aac" || ext == ".wmv" || ext == ".mkv" || ext == ".webm";
}

std::unique_ptr<Track> loadTrackMediaFoundation(const std::string& path, unsigned targetSampleRate) {
    ensureMfStartup();
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool needUninit = SUCCEEDED(hrCom);

    std::unique_ptr<Track> result;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* partial = nullptr;
    IMFMediaType* actual = nullptr;
    UINT32 ch = 2, sr = targetSampleRate, bits = 32;
    GUID subType = MFAudioFormat_Float;
    bool isFloat = true;

    std::wstring wpath = pathToWide(path);
    HRESULT hr = MFCreateSourceReaderFromURL(wpath.c_str(), nullptr, &reader);
    if (FAILED(hr) || !reader) goto done;

    reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE))) goto done;

    // Request uncompressed PCM Float first; if rejected, request 16-bit PCM.
    hr = MFCreateMediaType(&partial);
    if (FAILED(hr)) goto done;
    partial->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
    partial->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
    hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partial);
    if (FAILED(hr)) {
        partial->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        hr = reader->SetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, partial);
        if (FAILED(hr)) goto done;
    }

    hr = reader->GetCurrentMediaType(DWORD(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual);
    if (FAILED(hr)) goto done;

    actual->GetGUID(MF_MT_SUBTYPE, &subType);
    actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &ch);
    actual->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &sr);
    actual->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits);
    isFloat = (subType == MFAudioFormat_Float);
    if (ch == 0 || sr == 0 || bits == 0) goto done;

    {
        std::vector<float> raw;
        raw.reserve(size_t(sr) * 2 * 60);
        const size_t bytesPerSample = bits / 8;
        const size_t bytesPerFrame = bytesPerSample * ch;
        if (bytesPerFrame == 0) goto done;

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
                    if (SUCCEEDED(buf->Lock(&data, nullptr, &bytes)) && data && bytes >= bytesPerFrame) {
                        size_t frames = bytes / bytesPerFrame;
                        size_t oldSz = raw.size();
                        raw.resize(oldSz + frames * 2);
                        float* dst = raw.data() + oldSz;

                        if (isFloat && bits == 32) {
                            const float* f = reinterpret_cast<const float*>(data);
                            if (ch == 2) std::memcpy(dst, f, frames * 2 * sizeof(float));
                            else if (ch == 1) for (size_t i = 0; i < frames; ++i) dst[2*i] = dst[2*i+1] = f[i];
                            else for (size_t i = 0; i < frames; ++i) { dst[2*i] = f[i*ch]; dst[2*i+1] = f[i*ch+1]; }
                        } else if (!isFloat && bits == 16) {
                            const int16_t* p = reinterpret_cast<const int16_t*>(data);
                            constexpr float inv = 1.0f / 32768.0f;
                            if (ch == 1) for (size_t i = 0; i < frames; ++i) dst[2*i] = dst[2*i+1] = p[i] * inv;
                            else for (size_t i = 0; i < frames; ++i) { dst[2*i] = p[i*ch] * inv; dst[2*i+1] = p[i*ch+1] * inv; }
                        } else if (!isFloat && bits == 24) {
                            constexpr float inv = 1.0f / 8388608.0f;
                            auto read24 = [](const BYTE* q) -> float {
                                int32_t v = int32_t(q[0]) | (int32_t(q[1]) << 8) | (int32_t(q[2]) << 16);
                                if (v & 0x800000) v |= 0xFF000000;
                                return float(v) * inv;
                            };
                            for (size_t i = 0; i < frames; ++i) {
                                const BYTE* fr = data + i * bytesPerFrame;
                                dst[2*i] = read24(fr);
                                dst[2*i+1] = (ch >= 2) ? read24(fr + 3) : dst[2*i];
                            }
                        } else if (!isFloat && bits == 32) {
                            const int32_t* p = reinterpret_cast<const int32_t*>(data);
                            constexpr float inv = 1.0f / 2147483648.0f;
                            if (ch == 1) for (size_t i = 0; i < frames; ++i) dst[2*i] = dst[2*i+1] = float(p[i]) * inv;
                            else for (size_t i = 0; i < frames; ++i) { dst[2*i] = float(p[i*ch]) * inv; dst[2*i+1] = float(p[i*ch+1]) * inv; }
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
    // Route MP4/MOV/M4A/WMV directly to Media Foundation so miniaudio never mis-parses them!
    if (isMp4Like(path)) {
        return loadTrackMediaFoundation(path, targetSampleRate);
    }

    // Fast path: miniaudio (wide path for full Spanish/Unicode support!) for WAV / MP3 / FLAC
    std::wstring wpath = pathToWide(path);
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, targetSampleRate);
    ma_decoder dec;
    if (ma_decoder_init_file_w(wpath.c_str(), &cfg, &dec) == MA_SUCCESS) {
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

    return loadTrackMediaFoundation(path, targetSampleRate);
}

} // namespace fdj
