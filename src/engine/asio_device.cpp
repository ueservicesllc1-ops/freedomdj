// Freedom DJ - GPL-3.0-or-later
#include "engine/asio_device.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "asiosys.h"
#include "asio.h"
#include "asiodrivers.h"

extern AsioDrivers* asioDrivers;
bool loadAsioDriver(char* name);

namespace fdj {

namespace {

struct State {
    AsioRenderCallback cb;
    long bufferSize = 0;
    long numOut = 0;               // channels we opened (2 or 4)
    ASIOBufferInfo infos[4]{};
    ASIOChannelInfo chInfo[4]{};
    std::vector<float> master, phones; // interleaved stereo scratch
    bool outputReady = false;      // driver supports ASIOOutputReady
    bool active = false;
} g;

inline int32_t toInt(float v, double scale) {
    double x = std::clamp(double(v), -1.0, 1.0) * scale;
    return int32_t(std::lrint(x));
}

// Convert one channel (stride-2 interleaved float) into the driver's native buffer.
void writeChannel(const float* src, void* dst, long frames, ASIOSampleType type) {
    switch (type) {
        case ASIOSTInt16LSB: { auto* d = static_cast<int16_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = int16_t(toInt(src[2*i], 32767.0)); break; }
        case ASIOSTInt24LSB: { auto* d = static_cast<uint8_t*>(dst);
            for (long i = 0; i < frames; ++i) { int32_t v = toInt(src[2*i], 8388607.0); d[3*i] = uint8_t(v); d[3*i+1] = uint8_t(v >> 8); d[3*i+2] = uint8_t(v >> 16); } break; }
        case ASIOSTInt32LSB: { auto* d = static_cast<int32_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = toInt(src[2*i], 2147483647.0); break; }
        case ASIOSTInt32LSB24: { auto* d = static_cast<int32_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = toInt(src[2*i], 8388607.0); break; }
        case ASIOSTInt32LSB20: { auto* d = static_cast<int32_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = toInt(src[2*i], 524287.0); break; }
        case ASIOSTInt32LSB18: { auto* d = static_cast<int32_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = toInt(src[2*i], 131071.0); break; }
        case ASIOSTInt32LSB16: { auto* d = static_cast<int32_t*>(dst); for (long i = 0; i < frames; ++i) d[i] = toInt(src[2*i], 32767.0); break; }
        case ASIOSTFloat32LSB: { auto* d = static_cast<float*>(dst); for (long i = 0; i < frames; ++i) d[i] = src[2*i]; break; }
        case ASIOSTFloat64LSB: { auto* d = static_cast<double*>(dst); for (long i = 0; i < frames; ++i) d[i] = src[2*i]; break; }
        default: std::memset(dst, 0, size_t(frames) * 4); break; // unsupported format (e.g. big-endian/DSD): silence
    }
}

size_t bytesPerSample(ASIOSampleType t) {
    switch (t) {
        case ASIOSTInt16LSB: return 2;
        case ASIOSTInt24LSB: return 3;
        case ASIOSTFloat64LSB: return 8;
        default: return 4;
    }
}

void bufferSwitchImpl(long index) {
    if (!g.active) return;
    const long n = g.bufferSize;
    g.cb(g.master.data(), g.numOut >= 4 ? g.phones.data() : nullptr, unsigned(n));
    for (long c = 0; c < g.numOut; ++c) {
        const float* src = (c < 2 ? g.master.data() : g.phones.data()) + (c & 1);
        writeChannel(src, g.infos[c].buffers[index], n, g.chInfo[c].type);
    }
    if (g.outputReady) ASIOOutputReady();
}

void bufferSwitch(long index, ASIOBool) { bufferSwitchImpl(index); }
void sampleRateDidChange(ASIOSampleRate) {}
long asioMessage(long selector, long value, void*, double*) {
    switch (selector) {
        case kAsioSelectorSupported:
            return (value == kAsioEngineVersion || value == kAsioResetRequest || value == kAsioSupportsTimeInfo ||
                    value == kAsioResyncRequest || value == kAsioLatenciesChanged) ? 1 : 0;
        case kAsioEngineVersion: return 2;
        case kAsioSupportsTimeInfo: return 0;
        case kAsioSupportsTimeCode: return 0;
        default: return 0;
    }
}
ASIOTime* bufferSwitchTimeInfo(ASIOTime* t, long index, ASIOBool) { bufferSwitchImpl(index); return t; }

} // namespace

std::vector<std::string> AsioDevice::listDrivers() {
    std::vector<std::string> out;
    if (!asioDrivers) asioDrivers = new AsioDrivers();
    char* names[32];
    char buf[32][64];
    for (int i = 0; i < 32; ++i) names[i] = buf[i];
    long n = asioDrivers->getDriverNames(names, 32);
    for (long i = 0; i < n; ++i) out.emplace_back(names[i]);
    return out;
}

bool AsioDevice::start(const std::string& driver, unsigned sampleRate, unsigned bufferFrames, AsioRenderCallback cb) {
    stop();
    info_ = {};
    info_.driver = driver;
    auto fail = [&](const std::string& m) { info_.error = m; return false; };

    std::string name = driver;
    if (!loadAsioDriver(name.data())) return fail("cannot load driver");
    ASIODriverInfo di{};
    di.sysRef = GetDesktopWindow();
    if (ASIOInit(&di) != ASE_OK) { asioDrivers->removeCurrentDriver(); return fail(std::string("ASIOInit failed: ") + di.errorMessage); }

    auto cleanup = [&] { ASIOExit(); asioDrivers->removeCurrentDriver(); };

    long inCh = 0, outCh = 0;
    if (ASIOGetChannels(&inCh, &outCh) != ASE_OK || outCh < 2) { cleanup(); return fail("driver has < 2 outputs"); }

    long mn = 0, mx = 0, pref = 0, gran = 0;
    if (ASIOGetBufferSize(&mn, &mx, &pref, &gran) != ASE_OK) { cleanup(); return fail("ASIOGetBufferSize failed"); }
    long size = bufferFrames ? std::clamp<long>(long(bufferFrames), mn, mx) : pref;

    if (ASIOCanSampleRate(sampleRate) != ASE_OK || ASIOSetSampleRate(sampleRate) != ASE_OK) { cleanup(); return fail("sample rate not supported"); }

    g.numOut = outCh >= 4 ? 4 : 2;
    for (long c = 0; c < g.numOut; ++c) {
        g.infos[c] = {};
        g.infos[c].isInput = ASIOFalse;
        g.infos[c].channelNum = c;
    }
    static ASIOCallbacks callbacks;
    callbacks.bufferSwitch = &bufferSwitch;
    callbacks.sampleRateDidChange = &sampleRateDidChange;
    callbacks.asioMessage = &asioMessage;
    callbacks.bufferSwitchTimeInfo = &bufferSwitchTimeInfo;

    if (ASIOCreateBuffers(g.infos, g.numOut, size, &callbacks) != ASE_OK) { cleanup(); return fail("ASIOCreateBuffers failed"); }
    for (long c = 0; c < g.numOut; ++c) {
        g.chInfo[c] = {};
        g.chInfo[c].channel = c;
        g.chInfo[c].isInput = ASIOFalse;
        ASIOGetChannelInfo(&g.chInfo[c]);
    }
    g.bufferSize = size;
    g.master.assign(size_t(size) * 2, 0.f);
    g.phones.assign(size_t(size) * 2, 0.f);
    g.cb = std::move(cb);
    g.outputReady = ASIOOutputReady() == ASE_OK;

    long inLat = 0, outLat = 0;
    ASIOGetLatencies(&inLat, &outLat);
    info_.sampleRate = sampleRate;
    info_.bufferFrames = unsigned(size);
    info_.outputChannels = unsigned(outCh);
    info_.outputLatencyMs = 1000.0 * double(outLat) / sampleRate;
    info_.inputLatencyMs = 1000.0 * double(inLat) / sampleRate;

    g.active = true;
    if (ASIOStart() != ASE_OK) { g.active = false; ASIODisposeBuffers(); cleanup(); return fail("ASIOStart failed"); }
    running_ = true;
    return true;
}

void AsioDevice::stop() {
    if (!running_) return;
    g.active = false;
    ASIOStop();
    ASIODisposeBuffers();
    ASIOExit();
    if (asioDrivers) asioDrivers->removeCurrentDriver();
    running_ = false;
}

void AsioDevice::openControlPanel() { if (running_) ASIOControlPanel(); }

} // namespace fdj
