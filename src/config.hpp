#pragma once
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

struct VizConfig {
    static constexpr int MAX_SCENES = 128;

    int sceneIdx = 0;
    bool autoCycle = true;
    bool shuffle = true;
    int cycleSeconds = 30;
    bool fadeTransitions = true;
    bool smoothMode = false;      // false = Punchy, true = Chill
    bool autoGain = true;
    float sensitivity = 1.0f;
    bool blackOnSilence = false;  // false = Calm breath, true = Fade to black
    bool alwaysOnTop = false;
    bool borderless = false;
    bool ecoMode = false;
    bool keepAwake = true;
    bool showOsdToast = true;
    bool autoScenes[MAX_SCENES]{};

    VizConfig() {
        for (int i = 0; i < MAX_SCENES; ++i) autoScenes[i] = true;
    }

    int enabledAutoCount(int totalScenes) const {
        int c = 0;
        for (int i = 0; i < totalScenes && i < MAX_SCENES; ++i) {
            if (autoScenes[i]) ++c;
        }
        return c;
    }

    static std::mt19937& rng() {
        static std::mt19937 gen([]() {
            std::random_device rd;
            return rd() ^ static_cast<unsigned int>(GetTickCount64());
        }());
        return gen;
    }

    int randomScene(int currentIdx, int totalScenes, bool respectAutoMask = true) const {
        if (totalScenes <= 0) return 0;
        int candidates[MAX_SCENES];
        int count = 0;
        int cur = ((currentIdx % totalScenes) + totalScenes) % totalScenes;
        for (int i = 0; i < totalScenes && i < MAX_SCENES; ++i) {
            if (respectAutoMask && !autoScenes[i]) continue;
            if (i != cur) candidates[count++] = i;
        }
        if (count == 0) return cur;
        std::uniform_int_distribution<int> dist(0, count - 1);
        return candidates[dist(rng())];
    }

    int nextAutoScene(int currentIdx, int totalScenes) const {
        if (totalScenes <= 0) return 0;
        if (shuffle) {
            return randomScene(currentIdx, totalScenes, true);
        }
        for (int step = 1; step <= totalScenes; ++step) {
            int cand = (currentIdx + step) % totalScenes;
            if (cand < MAX_SCENES && autoScenes[cand]) return cand;
        }
        return currentIdx % totalScenes;
    }
};

inline std::wstring getConfigPath() {
    wchar_t exePath[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) return L"liteviz.ini";
    std::wstring path(exePath, len);
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        path.resize(slash + 1);
    } else {
        path.clear();
    }
    path += L"liteviz.ini";
    return path;
}

inline void loadConfig(VizConfig& cfg, int totalScenes) {
    std::wstring path = getConfigPath();
    FILE* f = _wfopen(path.c_str(), L"r");
    if (!f) return;

    char line[256];
    while (std::fgets(line, sizeof(line), f)) {
        char* eq = std::strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char* key = line;
        char* val = eq + 1;

        auto trim = [](char* s) {
            while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
            size_t n = std::strlen(s);
            while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
                s[--n] = '\0';
            }
            return s;
        };
        key = trim(key);
        val = trim(val);

        auto toBool = [](const char* v) { return std::atoi(v) != 0; };

        if (std::strcmp(key, "sceneIdx") == 0) {
            cfg.sceneIdx = std::clamp(std::atoi(val), 0, std::max(0, totalScenes - 1));
        } else if (std::strcmp(key, "autoCycle") == 0) {
            cfg.autoCycle = toBool(val);
        } else if (std::strcmp(key, "shuffle") == 0) {
            cfg.shuffle = toBool(val);
        } else if (std::strcmp(key, "cycleSeconds") == 0) {
            cfg.cycleSeconds = std::clamp(std::atoi(val), 5, 300);
        } else if (std::strcmp(key, "fadeTransitions") == 0) {
            cfg.fadeTransitions = toBool(val);
        } else if (std::strcmp(key, "smoothMode") == 0) {
            cfg.smoothMode = toBool(val);
        } else if (std::strcmp(key, "autoGain") == 0) {
            cfg.autoGain = toBool(val);
        } else if (std::strcmp(key, "sensitivity") == 0) {
            cfg.sensitivity = std::clamp(static_cast<float>(std::atof(val)), 0.25f, 4.0f);
        } else if (std::strcmp(key, "blackOnSilence") == 0) {
            cfg.blackOnSilence = toBool(val);
        } else if (std::strcmp(key, "alwaysOnTop") == 0) {
            cfg.alwaysOnTop = toBool(val);
        } else if (std::strcmp(key, "borderless") == 0) {
            cfg.borderless = toBool(val);
        } else if (std::strcmp(key, "ecoMode") == 0) {
            cfg.ecoMode = toBool(val);
        } else if (std::strcmp(key, "keepAwake") == 0) {
            cfg.keepAwake = toBool(val);
        } else if (std::strcmp(key, "showOsdToast") == 0) {
            cfg.showOsdToast = toBool(val);
        } else if (std::strncmp(key, "autoScene", 9) == 0) {
            int idx = std::atoi(key + 9);
            if (idx >= 0 && idx < VizConfig::MAX_SCENES) {
                cfg.autoScenes[idx] = toBool(val);
            }
        }
    }
    std::fclose(f);
}

inline void saveConfig(const VizConfig& cfg, int totalScenes) {
    std::wstring path = getConfigPath();
    FILE* f = _wfopen(path.c_str(), L"w");
    if (!f) return;

    std::fprintf(f, "[LiteViz]\n");
    std::fprintf(f, "sceneIdx=%d\n", cfg.sceneIdx);
    std::fprintf(f, "autoCycle=%d\n", cfg.autoCycle ? 1 : 0);
    std::fprintf(f, "shuffle=%d\n", cfg.shuffle ? 1 : 0);
    std::fprintf(f, "cycleSeconds=%d\n", cfg.cycleSeconds);
    std::fprintf(f, "fadeTransitions=%d\n", cfg.fadeTransitions ? 1 : 0);
    std::fprintf(f, "smoothMode=%d\n", cfg.smoothMode ? 1 : 0);
    std::fprintf(f, "autoGain=%d\n", cfg.autoGain ? 1 : 0);
    std::fprintf(f, "sensitivity=%.2f\n", cfg.sensitivity);
    std::fprintf(f, "blackOnSilence=%d\n", cfg.blackOnSilence ? 1 : 0);
    std::fprintf(f, "alwaysOnTop=%d\n", cfg.alwaysOnTop ? 1 : 0);
    std::fprintf(f, "borderless=%d\n", cfg.borderless ? 1 : 0);
    std::fprintf(f, "ecoMode=%d\n", cfg.ecoMode ? 1 : 0);
    std::fprintf(f, "keepAwake=%d\n", cfg.keepAwake ? 1 : 0);
    std::fprintf(f, "showOsdToast=%d\n", cfg.showOsdToast ? 1 : 0);
    for (int i = 0; i < totalScenes && i < VizConfig::MAX_SCENES; ++i) {
        std::fprintf(f, "autoScene%d=%d\n", i, cfg.autoScenes[i] ? 1 : 0);
    }
    std::fclose(f);
}
