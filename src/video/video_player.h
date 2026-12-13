// Freedom DJ - GPL-3.0-or-later
// Hardware-assisted Windows Media Foundation video decoder -> DirectX 11 texture.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11Texture2D;
struct ID3D11ShaderResourceView;

namespace fdj {

class VideoPlayer {
public:
    VideoPlayer() = default;
    ~VideoPlayer();
    VideoPlayer(const VideoPlayer&) = delete;
    VideoPlayer& operator=(const VideoPlayer&) = delete;

    // Open a video file on a background decode thread. Returns immediately; hasVideo() becomes true once opened.
    void open(const std::string& path);
    void close();

    // Called from UI thread every frame with the deck's current audible playback time and play state.
    void setTime(double seconds, bool playing) { targetSec_.store(seconds); playing_.store(playing); }

    // Upload newest decoded frame to GPU (UI thread). Returns SRV (or nullptr if no video).
    ID3D11ShaderResourceView* updateAndGetTexture(ID3D11Device* dev, ID3D11DeviceContext* ctx);

    bool hasVideo() const { return hasVideo_.load(); }
    int width() const { return width_.load(); }
    int height() const { return height_.load(); }

private:
    void decodeLoop(std::string path);
    void releaseGpu();

    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> hasVideo_{false};
    std::atomic<bool> playing_{false};
    std::atomic<double> targetSec_{0.0};
    std::atomic<int> width_{0}, height_{0};

    std::mutex frameMtx_;
    std::vector<uint8_t> frameBgra_;
    int frameW_ = 0, frameH_ = 0;
    uint64_t frameGen_ = 0;

    // UI/DX11 thread only
    ID3D11Texture2D* tex_ = nullptr;
    ID3D11ShaderResourceView* srv_ = nullptr;
    int texW_ = 0, texH_ = 0;
    uint64_t uploadedGen_ = 0;
};

} // namespace fdj
