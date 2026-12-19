#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

struct AudioSnapshot {
    static constexpr int NUM_BANDS = 64;
    static constexpr int WAVE_SIZE = 128;

    float bands[NUM_BANDS]{};
    float wave[WAVE_SIZE]{};
    float bass = 0.0f;
    float mid = 0.0f;
    float treble = 0.0f;
    float energy = 0.0f;
    float beat = 0.0f;
    float centroid = 0.5f;
    float signalLevel = 0.0f; // 0 = silent, 1 = active audio
    bool deviceActive = false;
};

class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool start();
    void stop();

    // Called from render thread each frame with delta time in seconds
    void updateAndGetSnapshot(float dt, AudioSnapshot& out);

    void adjustSensitivity(float delta);
    void setSensitivity(float v) { sensitivity_.store(std::clamp(v, 0.25f, 4.0f), std::memory_order_relaxed); }
    float getSensitivity() const { return sensitivity_.load(std::memory_order_relaxed); }

    void setSmoothMode(bool smooth) { smoothMode_.store(smooth, std::memory_order_relaxed); }
    bool isSmoothMode() const { return smoothMode_.load(std::memory_order_relaxed); }

    void setAutoGain(bool enabled) { autoGain_.store(enabled, std::memory_order_relaxed); }
    bool isAutoGain() const { return autoGain_.load(std::memory_order_relaxed); }

private:
    struct Impl;
    Impl* impl_ = nullptr;
    std::atomic<float> sensitivity_{1.0f};
    std::atomic<bool> smoothMode_{false};
    std::atomic<bool> autoGain_{true};
};
