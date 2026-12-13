// Freedom DJ - GPL-3.0-or-later
#include <miniaudio.h>

#include "engine/track.h"

namespace fdj {

std::unique_ptr<Track> loadTrack(const std::string& path, unsigned targetSampleRate) {
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, 2, targetSampleRate);
    ma_decoder dec;
    if (ma_decoder_init_file(path.c_str(), &cfg, &dec) != MA_SUCCESS) return nullptr;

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
    if (track->samples.empty()) return nullptr;
    return track;
}

} // namespace fdj
