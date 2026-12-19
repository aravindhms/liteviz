#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ksmedia.h>

#include "audio.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr GUID kSubtypeIeeeFloat = {
    0x00000003, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
};
constexpr GUID kSubtypePcm = {
    0x00000001, 0x0000, 0x0010, { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
};

constexpr float kPi = 3.14159265358979323846f;
constexpr int kFftSize = 2048;
constexpr int kFftLog2 = 11;
constexpr int kRingSize = 4096;

struct Complex {
    float re;
    float im;
};

void fftInPlace(Complex* data, int n, const int* bitrev) {
    for (int i = 0; i < n; ++i) {
        int j = bitrev[i];
        if (i < j) {
            Complex tmp = data[i];
            data[i] = data[j];
            data[j] = tmp;
        }
    }

    for (int len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * kPi / static_cast<float>(len);
        float wlenRe = std::cos(ang);
        float wlenIm = std::sin(ang);
        int half = len >> 1;

        for (int i = 0; i < n; i += len) {
            float wRe = 1.0f;
            float wIm = 0.0f;
            for (int j = 0; j < half; ++j) {
                Complex u = data[i + j];
                Complex t = data[i + j + half];
                float vRe = t.re * wRe - t.im * wIm;
                float vIm = t.re * wIm + t.im * wRe;
                data[i + j] = { u.re + vRe, u.im + vIm };
                data[i + j + half] = { u.re - vRe, u.im - vIm };
                float nextRe = wRe * wlenRe - wIm * wlenIm;
                wIm = wRe * wlenIm + wIm * wlenRe;
                wRe = nextRe;
            }
        }
    }
}

class DeviceNotifier final : public IMMNotificationClient {
public:
    explicit DeviceNotifier(std::atomic<bool>& flag) : flag_(flag) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG rc = static_cast<ULONG>(InterlockedDecrement(&refCount_));
        if (rc == 0) delete this;
        return rc;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) {
            flag_.store(true, std::memory_order_release);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    std::atomic<bool>& flag_;
    LONG refCount_ = 1;
};

} // namespace

struct AudioEngine::Impl {
    HANDLE thread = nullptr;
    HANDLE stopEvent = nullptr;
    SRWLOCK ringLock = SRWLOCK_INIT;

    float ring[kRingSize]{};
    int ringWrite = 0;
    std::atomic<uint64_t> lastPacketTick{0};
    std::atomic<int> sampleRate{48000};
    std::atomic<bool> deviceActive{false};
    std::atomic<bool> deviceChanged{false};

    // DSP tables & state (render thread only)
    float hann[kFftSize]{};
    int bitrev[kFftSize]{};
    Complex fftBuf[kFftSize]{};
    float rawBands[AudioSnapshot::NUM_BANDS]{};
    float prevBands[AudioSnapshot::NUM_BANDS]{};
    float smoothBands[AudioSnapshot::NUM_BANDS]{};
    float smoothWave[AudioSnapshot::WAVE_SIZE]{};

    float agcPeak = 0.08f;
    float prevBass = 0.0f;
    float bassAvg = 0.0f;
    float beatEnv = 0.0f;
    float bassSmooth = 0.0f;
    float midSmooth = 0.0f;
    float trebleSmooth = 0.0f;
    float energySmooth = 0.0f;
    float signalLevelSmooth = 0.0f;

    Impl() {
        for (int i = 0; i < kFftSize; ++i) {
            hann[i] = 0.5f * (1.0f - std::cos(2.0f * kPi * static_cast<float>(i) / static_cast<float>(kFftSize - 1)));
            int x = i;
            int r = 0;
            for (int b = 0; b < kFftLog2; ++b) {
                r = (r << 1) | (x & 1);
                x >>= 1;
            }
            bitrev[i] = r;
        }
    }

    void pushSamples(const float* samples, int count) {
        AcquireSRWLockExclusive(&ringLock);
        for (int i = 0; i < count; ++i) {
            ring[ringWrite] = samples[i];
            ringWrite = (ringWrite + 1) & (kRingSize - 1);
        }
        ReleaseSRWLockExclusive(&ringLock);
        lastPacketTick.store(GetTickCount64(), std::memory_order_relaxed);
    }

    void readLatest(float* out, int count) {
        AcquireSRWLockShared(&ringLock);
        int start = (ringWrite - count) & (kRingSize - 1);
        for (int i = 0; i < count; ++i) {
            out[i] = ring[(start + i) & (kRingSize - 1)];
        }
        ReleaseSRWLockShared(&ringLock);
    }

    static DWORD WINAPI captureThreadProc(LPVOID param) {
        auto* self = static_cast<Impl*>(param);
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool comInit = SUCCEEDED(hr);

        IMMDeviceEnumerator* enumerator = nullptr;
        DeviceNotifier* notifier = nullptr;
        hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                              __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator));
        if (SUCCEEDED(hr) && enumerator) {
            notifier = new DeviceNotifier(self->deviceChanged);
            enumerator->RegisterEndpointNotificationCallback(notifier);
        }

        while (WaitForSingleObject(self->stopEvent, 0) != WAIT_OBJECT_0) {
            self->deviceChanged.store(false, std::memory_order_release);
            if (!enumerator) {
                if (WaitForSingleObject(self->stopEvent, 500) == WAIT_OBJECT_0) break;
                continue;
            }

            IMMDevice* device = nullptr;
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
            if (FAILED(hr) || !device) {
                self->deviceActive.store(false, std::memory_order_relaxed);
                if (WaitForSingleObject(self->stopEvent, 500) == WAIT_OBJECT_0) break;
                continue;
            }

            IAudioClient* audioClient = nullptr;
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                  reinterpret_cast<void**>(&audioClient));
            device->Release();
            if (FAILED(hr) || !audioClient) {
                self->deviceActive.store(false, std::memory_order_relaxed);
                if (WaitForSingleObject(self->stopEvent, 500) == WAIT_OBJECT_0) break;
                continue;
            }

            WAVEFORMATEX* pwfx = nullptr;
            hr = audioClient->GetMixFormat(&pwfx);
            if (FAILED(hr) || !pwfx) {
                audioClient->Release();
                self->deviceActive.store(false, std::memory_order_relaxed);
                if (WaitForSingleObject(self->stopEvent, 500) == WAIT_OBJECT_0) break;
                continue;
            }

            bool isFloat = false;
            bool isPcm16 = false;
            if (pwfx->wFormatTag == WAVE_FORMAT_IEEE_FLOAT && pwfx->wBitsPerSample == 32) {
                isFloat = true;
            } else if (pwfx->wFormatTag == WAVE_FORMAT_PCM && pwfx->wBitsPerSample == 16) {
                isPcm16 = true;
            } else if (pwfx->wFormatTag == WAVE_FORMAT_EXTENSIBLE && pwfx->cbSize >= 22) {
                auto* ext = reinterpret_cast<WAVEFORMATEXTENSIBLE*>(pwfx);
                if (IsEqualGUID(ext->SubFormat, kSubtypeIeeeFloat) && pwfx->wBitsPerSample == 32) {
                    isFloat = true;
                } else if (IsEqualGUID(ext->SubFormat, kSubtypePcm) && pwfx->wBitsPerSample == 16) {
                    isPcm16 = true;
                }
            }

            const int channels = std::max<int>(1, pwfx->nChannels);
            self->sampleRate.store(static_cast<int>(pwfx->nSamplesPerSec), std::memory_order_relaxed);

            // 30ms buffer duration in 100-ns units
            REFERENCE_TIME bufferDuration = 300000;
            hr = audioClient->Initialize(AUDCLNT_SHAREMODE_SHARED,
                                         AUDCLNT_STREAMFLAGS_LOOPBACK,
                                         bufferDuration, 0, pwfx, nullptr);
            CoTaskMemFree(pwfx);

            IAudioCaptureClient* captureClient = nullptr;
            if (SUCCEEDED(hr)) {
                hr = audioClient->GetService(__uuidof(IAudioCaptureClient),
                                             reinterpret_cast<void**>(&captureClient));
            }
            if (SUCCEEDED(hr) && captureClient) {
                hr = audioClient->Start();
            }

            if (FAILED(hr) || !captureClient) {
                if (captureClient) captureClient->Release();
                audioClient->Release();
                self->deviceActive.store(false, std::memory_order_relaxed);
                if (WaitForSingleObject(self->stopEvent, 500) == WAIT_OBJECT_0) break;
                continue;
            }

            self->deviceActive.store(true, std::memory_order_relaxed);
            float monoBuf[2048];

            while (WaitForSingleObject(self->stopEvent, 6) != WAIT_OBJECT_0) {
                if (self->deviceChanged.load(std::memory_order_acquire)) {
                    break;
                }

                UINT32 packetLength = 0;
                hr = captureClient->GetNextPacketSize(&packetLength);
                if (FAILED(hr)) break;

                bool streamError = false;
                while (packetLength > 0) {
                    BYTE* pData = nullptr;
                    UINT32 numFrames = 0;
                    DWORD flags = 0;
                    hr = captureClient->GetBuffer(&pData, &numFrames, &flags, nullptr, nullptr);
                    if (FAILED(hr)) {
                        streamError = true;
                        break;
                    }

                    if (numFrames > 0) {
                        UINT32 offset = 0;
                        while (offset < numFrames) {
                            UINT32 chunk = std::min<UINT32>(numFrames - offset, 2048);
                            if (flags & AUDCLNT_BUFFERFLAGS_SILENT) {
                                std::memset(monoBuf, 0, chunk * sizeof(float));
                            } else if (isFloat) {
                                const float* f = reinterpret_cast<const float*>(pData) + offset * channels;
                                for (UINT32 i = 0; i < chunk; ++i) {
                                    float sum = 0.0f;
                                    for (int c = 0; c < channels; ++c) {
                                        sum += f[i * channels + c];
                                    }
                                    monoBuf[i] = sum / static_cast<float>(channels);
                                }
                            } else if (isPcm16) {
                                const int16_t* s = reinterpret_cast<const int16_t*>(pData) + offset * channels;
                                constexpr float inv32768 = 1.0f / 32768.0f;
                                for (UINT32 i = 0; i < chunk; ++i) {
                                    float sum = 0.0f;
                                    for (int c = 0; c < channels; ++c) {
                                        sum += static_cast<float>(s[i * channels + c]) * inv32768;
                                    }
                                    monoBuf[i] = sum / static_cast<float>(channels);
                                }
                            } else {
                                std::memset(monoBuf, 0, chunk * sizeof(float));
                            }
                            self->pushSamples(monoBuf, static_cast<int>(chunk));
                            offset += chunk;
                        }
                    }

                    captureClient->ReleaseBuffer(numFrames);
                    hr = captureClient->GetNextPacketSize(&packetLength);
                    if (FAILED(hr)) {
                        streamError = true;
                        break;
                    }
                }

                if (streamError) break;
            }

            audioClient->Stop();
            captureClient->Release();
            audioClient->Release();
        }

        if (enumerator) {
            if (notifier) {
                enumerator->UnregisterEndpointNotificationCallback(notifier);
                notifier->Release();
            }
            enumerator->Release();
        }
        if (comInit) CoUninitialize();
        return 0;
    }
};

AudioEngine::~AudioEngine() {
    stop();
}

bool AudioEngine::start() {
    if (impl_) return true;
    impl_ = new Impl();
    impl_->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!impl_->stopEvent) {
        delete impl_;
        impl_ = nullptr;
        return false;
    }
    impl_->thread = CreateThread(nullptr, 0, Impl::captureThreadProc, impl_, 0, nullptr);
    if (!impl_->thread) {
        CloseHandle(impl_->stopEvent);
        delete impl_;
        impl_ = nullptr;
        return false;
    }
    return true;
}

void AudioEngine::stop() {
    if (!impl_) return;
    if (impl_->stopEvent) SetEvent(impl_->stopEvent);
    if (impl_->thread) {
        WaitForSingleObject(impl_->thread, 2000);
        CloseHandle(impl_->thread);
    }
    if (impl_->stopEvent) CloseHandle(impl_->stopEvent);
    delete impl_;
    impl_ = nullptr;
}

void AudioEngine::adjustSensitivity(float delta) {
    float v = sensitivity_.load(std::memory_order_relaxed) + delta;
    v = std::clamp(v, 0.25f, 4.0f);
    sensitivity_.store(v, std::memory_order_relaxed);
}

void AudioEngine::updateAndGetSnapshot(float dt, AudioSnapshot& out) {
    if (!impl_) {
        out = AudioSnapshot{};
        return;
    }

    dt = std::clamp(dt, 0.001f, 0.1f);
    out.deviceActive = impl_->deviceActive.load(std::memory_order_relaxed);

    float samples[kFftSize];
    impl_->readLatest(samples, kFftSize);

    // WASAPI loopback stops sending packets when no audio stream is active.
    // If no packets arrived in the last 90ms, fade signal to true silence.
    const uint64_t now = GetTickCount64();
    const uint64_t lastTick = impl_->lastPacketTick.load(std::memory_order_relaxed);
    const bool recentPacket = (lastTick != 0) && ((now - lastTick) < 90);

    float rmsSum = 0.0f;
    if (recentPacket) {
        for (int i = 0; i < kFftSize; ++i) {
            rmsSum += samples[i] * samples[i];
        }
    } else {
        std::memset(samples, 0, sizeof(samples));
    }
    const float rms = std::sqrt(rmsSum / static_cast<float>(kFftSize));
    const bool hasAudio = recentPacket && (rms > 1e-4f);

    // Auto-gain control
    const float sens = sensitivity_.load(std::memory_order_relaxed);
    const bool useAgc = autoGain_.load(std::memory_order_relaxed);

    if (hasAudio && useAgc) {
        float targetPeak = std::max(rms * 2.4f, 0.004f);
        float agcRate = (targetPeak > impl_->agcPeak) ? (1.0f - std::exp(-dt * 6.0f))
                                                      : (1.0f - std::exp(-dt * 0.35f));
        impl_->agcPeak += (targetPeak - impl_->agcPeak) * agcRate;
    } else if (!useAgc) {
        impl_->agcPeak = 0.08f;
    }

    const float gain = (useAgc ? (0.45f / std::max(impl_->agcPeak, 0.004f)) : 3.5f) * sens;

    // FFT
    for (int i = 0; i < kFftSize; ++i) {
        impl_->fftBuf[i] = { samples[i] * impl_->hann[i], 0.0f };
    }
    fftInPlace(impl_->fftBuf, kFftSize, impl_->bitrev);

    const float sr = static_cast<float>(std::max(8000, impl_->sampleRate.load(std::memory_order_relaxed)));
    const float binHz = sr / static_cast<float>(kFftSize);
    const int halfBins = kFftSize / 2;

    // Map FFT magnitudes to 64 log-spaced perceptual bands (28 Hz .. 15500 Hz)
    constexpr float fMin = 28.0f;
    const float fMax = std::min(15500.0f, sr * 0.45f);
    const float logRatio = std::log(fMax / fMin);

    float weightedCentroidNum = 0.0f;
    float weightedCentroidDen = 0.0f;

    for (int b = 0; b < AudioSnapshot::NUM_BANDS; ++b) {
        float t0 = static_cast<float>(b) / static_cast<float>(AudioSnapshot::NUM_BANDS);
        float t1 = static_cast<float>(b + 1) / static_cast<float>(AudioSnapshot::NUM_BANDS);
        float freq0 = fMin * std::exp(logRatio * t0);
        float freq1 = fMin * std::exp(logRatio * t1);

        float bin0 = freq0 / binHz;
        float bin1 = freq1 / binHz;

        float mag = 0.0f;
        if (bin1 - bin0 < 1.0f) {
            // Interpolate smoothly for low-frequency bands where bins are sparse
            float center = 0.5f * (bin0 + bin1);
            int idx0 = std::clamp(static_cast<int>(std::floor(center)), 1, halfBins - 2);
            float frac = center - static_cast<float>(idx0);
            auto binMag = [&](int idx) {
                float re = impl_->fftBuf[idx].re;
                float im = impl_->fftBuf[idx].im;
                return std::sqrt(re * re + im * im);
            };
            mag = binMag(idx0) * (1.0f - frac) + binMag(idx0 + 1) * frac;
        } else {
            int i0 = std::clamp(static_cast<int>(std::floor(bin0)), 1, halfBins - 1);
            int i1 = std::clamp(static_cast<int>(std::ceil(bin1)), i0 + 1, halfBins);
            float sumSq = 0.0f;
            for (int k = i0; k < i1; ++k) {
                float re = impl_->fftBuf[k].re;
                float im = impl_->fftBuf[k].im;
                sumSq += re * re + im * im;
            }
            mag = std::sqrt(sumSq / static_cast<float>(i1 - i0));
        }

        // Normalize broadband FFT magnitude (~sqrt(N) scaling) with gentle high-frequency tilt
        float normMag = (mag / 18.0f) * gain;
        float tilt = 0.85f + 1.55f * t0;
        float val = std::log1p(normMag * tilt * 3.4f) * 0.58f;
        val = std::clamp(val, 0.0f, 1.35f);

        impl_->rawBands[b] = val;
        weightedCentroidNum += t0 * val;
        weightedCentroidDen += val;
    }

    // Smoothing (punchy vs chill)
    const bool smooth = smoothMode_.load(std::memory_order_relaxed);
    const float attackRate = smooth ? 12.0f : 34.0f;
    const float releaseRate = smooth ? 4.5f : 11.0f;
    const float atk = 1.0f - std::exp(-dt * attackRate);
    const float rel = 1.0f - std::exp(-dt * releaseRate);

    for (int b = 0; b < AudioSnapshot::NUM_BANDS; ++b) {
        float target = hasAudio ? impl_->rawBands[b] : 0.0f;
        float cur = impl_->smoothBands[b];
        cur += (target - cur) * ((target > cur) ? atk : rel);
        impl_->smoothBands[b] = cur;
        out.bands[b] = cur;
    }

    // Aggregate bass / mid / treble
    auto avgRange = [&](int a, int b) {
        float s = 0.0f;
        for (int i = a; i < b; ++i) s += out.bands[i];
        return s / static_cast<float>(b - a);
    };
    float rawBass = avgRange(0, 14);     // ~28 - 180 Hz
    float rawMid = avgRange(14, 40);     // ~180 - 2.3 kHz
    float rawTreble = avgRange(40, 64);  // ~2.3 - 15.5 kHz
    float rawEnergy = std::clamp(rms * gain * 2.6f, 0.0f, 1.3f);

    float bandRate = 1.0f - std::exp(-dt * (smooth ? 8.0f : 18.0f));
    impl_->bassSmooth += (rawBass - impl_->bassSmooth) * bandRate;
    impl_->midSmooth += (rawMid - impl_->midSmooth) * bandRate;
    impl_->trebleSmooth += (rawTreble - impl_->trebleSmooth) * bandRate;
    impl_->energySmooth += ((hasAudio ? rawEnergy : 0.0f) - impl_->energySmooth) * bandRate;

    // Beat / onset detection from positive bass & low-mid flux
    float bassDelta = std::max(0.0f, rawBass - impl_->prevBass);
    impl_->prevBass = rawBass;
    impl_->bassAvg += (rawBass - impl_->bassAvg) * (1.0f - std::exp(-dt * 2.5f));
    if (hasAudio && bassDelta > 0.045f && rawBass > impl_->bassAvg * 1.08f) {
        float hit = std::clamp((bassDelta * 6.5f) + (rawBass - impl_->bassAvg) * 1.5f, 0.0f, 1.0f);
        impl_->beatEnv = std::max(impl_->beatEnv, hit);
    }
    impl_->beatEnv *= std::exp(-dt * (smooth ? 5.0f : 8.5f));

    // Smooth signal presence (0 = silent, 1 = active)
    float sigTarget = hasAudio ? 1.0f : 0.0f;
    float sigRate = 1.0f - std::exp(-dt * (hasAudio ? 8.0f : 1.8f));
    impl_->signalLevelSmooth += (sigTarget - impl_->signalLevelSmooth) * sigRate;

    // Downsampled live waveform (most recent 1024 samples -> 128 points)
    const int waveSpan = 1024;
    const int waveOffset = kFftSize - waveSpan;
    const int stride = waveSpan / AudioSnapshot::WAVE_SIZE;
    const float waveLerp = 1.0f - std::exp(-dt * (smooth ? 16.0f : 32.0f));
    for (int i = 0; i < AudioSnapshot::WAVE_SIZE; ++i) {
        float sum = 0.0f;
        for (int k = 0; k < stride; ++k) {
            sum += samples[waveOffset + i * stride + k];
        }
        float v = (sum / static_cast<float>(stride)) * gain * 0.85f;
        v = hasAudio ? std::clamp(v, -1.0f, 1.0f) : 0.0f;
        impl_->smoothWave[i] += (v - impl_->smoothWave[i]) * waveLerp;
        out.wave[i] = impl_->smoothWave[i];
    }

    out.bass = impl_->bassSmooth;
    out.mid = impl_->midSmooth;
    out.treble = impl_->trebleSmooth;
    out.energy = impl_->energySmooth;
    out.beat = impl_->beatEnv;
    out.centroid = (weightedCentroidDen > 1e-4f) ? std::clamp(weightedCentroidNum / weightedCentroidDen, 0.0f, 1.0f) : 0.5f;
    out.signalLevel = impl_->signalLevelSmooth;
}
