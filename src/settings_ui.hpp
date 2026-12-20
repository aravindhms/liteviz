#pragma once
#include "config.hpp"
#include "osd.hpp"
#include "shaders.hpp"

#include <d3d11.h>
#include <algorithm>
#include <cstdio>
#include <vector>

struct SettingsActions {
    enum Type {
        None = 0,
        Close,
        ToggleAutoScene,
        PreviewScene,
        SelectAllAuto,
        SelectOnlyCurrentAuto,
        ToggleAutoCycle,
        ToggleShuffle,
        RandomizeNow,
        StepInterval,
        ToggleTransition,
        ToggleSmoothMode,
        ToggleAutoGain,
        StepSensitivity,
        ToggleBlackOnSilence,
        CycleDisplayMode,
        ToggleAlwaysOnTop,
        ToggleEcoMode,
        ToggleKeepAwake,
        ToggleOsdToast,
        ResetDefaults,
    };
};

struct HitTarget {
    float x = 0, y = 0, w = 0, h = 0;
    SettingsActions::Type action = SettingsActions::None;
    int param = 0;
    int rowIndex = -1;

    bool contains(float px, float py) const {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

class SettingsMenu {
public:
    bool open = false;
    int selectedRow = 0; // 0..kSceneCount-1 = viz cards, kSceneCount..totalRows-1 = options
    int hoverTargetIdx = -1;

    static constexpr int kGridCols = 9;
    static constexpr int kGridRows = (kSceneCount + kGridCols - 1) / kGridCols;
    static constexpr int kOptRows = 7;
    static constexpr int kOptionCount = kOptRows * 2;
    int totalRows() const { return kSceneCount + kOptionCount; }

    void moveSelectionVertical(int dy) {
        if (selectedRow < kSceneCount) {
            int col = selectedRow % kGridCols;
            int row = selectedRow / kGridCols;
            int nextRow = row + dy;
            if (nextRow < 0) {
                selectedRow = totalRows() - 1;
            } else if (nextRow < kGridRows) {
                int cand = nextRow * kGridCols + col;
                selectedRow = std::min(cand, kSceneCount - 1);
            } else {
                selectedRow = kSceneCount + (col >= (kGridCols / 2) ? kOptRows : 0);
            }
        } else {
            int opt = selectedRow - kSceneCount;
            int col = opt / kOptRows; // 0 or 1
            int row = opt % kOptRows;
            int nextRow = row + dy;
            if (nextRow < 0) {
                int baseRow = (kGridRows - 1) * kGridCols;
                selectedRow = std::min(baseRow + (col == 0 ? 1 : (kGridCols - 1)), kSceneCount - 1);
            } else if (nextRow >= kOptRows) {
                selectedRow = (col == 0) ? (kSceneCount + kOptRows) : 0;
            } else {
                selectedRow = kSceneCount + col * kOptRows + nextRow;
            }
        }
    }

    bool handleHorizontal(int dx, SettingsActions::Type& outAction, int& outParam) {
        outAction = SettingsActions::None;
        outParam = 0;
        if (selectedRow < kSceneCount) {
            int col = selectedRow % kGridCols;
            int row = selectedRow / kGridCols;
            int nextCol = ((col + dx) % kGridCols + kGridCols) % kGridCols;
            selectedRow = std::min(row * kGridCols + nextCol, kSceneCount - 1);
            return false;
        }
        int opt = selectedRow - kSceneCount;
        // On steppers, Left/Right adjusts value; on toggles, Left/Right toggles or switches column
        if (opt == 2 || opt == 6) {
            getSelectedAction(dx, false, outAction, outParam);
            return true;
        }
        int col = opt / kOptRows;
        int row = opt % kOptRows;
        int nextCol = (col + (dx >= 0 ? 1 : 1)) % 2;
        selectedRow = kSceneCount + nextCol * kOptRows + row;
        return false;
    }

    void updateHover(float mx, float my) {
        hoverTargetIdx = -1;
        for (int i = static_cast<int>(targets_.size()) - 1; i >= 0; --i) {
            if (targets_[i].contains(mx, my)) {
                hoverTargetIdx = i;
                if (targets_[i].rowIndex >= 0) {
                    selectedRow = targets_[i].rowIndex;
                }
                break;
            }
        }
    }

    bool hitTest(float mx, float my, SettingsActions::Type& outAction, int& outParam) const {
        outAction = SettingsActions::None;
        outParam = 0;
        if (!open) return false;

        for (int i = static_cast<int>(targets_.size()) - 1; i >= 0; --i) {
            if (targets_[i].contains(mx, my)) {
                outAction = targets_[i].action;
                outParam = targets_[i].param;
                return true;
            }
        }
        if (mx < panelX_ || mx > panelX_ + panelW_ || my < panelY_ || my > panelY_ + panelH_) {
            outAction = SettingsActions::Close;
            return true;
        }
        return true;
    }

    void getSelectedAction(int dir, bool spaceOrToggle, SettingsActions::Type& outAction, int& outParam) const {
        outAction = SettingsActions::None;
        outParam = 0;
        if (selectedRow < kSceneCount) {
            outAction = spaceOrToggle ? SettingsActions::ToggleAutoScene : SettingsActions::PreviewScene;
            outParam = selectedRow;
            return;
        }
        int opt = selectedRow - kSceneCount;
        switch (opt) {
        case 0: outAction = SettingsActions::ToggleAutoCycle; break;
        case 1: outAction = SettingsActions::ToggleShuffle; break;
        case 2: outAction = SettingsActions::StepInterval; outParam = (dir == 0 ? 1 : dir); break;
        case 3: outAction = SettingsActions::ToggleTransition; break;
        case 4: outAction = SettingsActions::ToggleSmoothMode; break;
        case 5: outAction = SettingsActions::ToggleAutoGain; break;
        case 6: outAction = SettingsActions::StepSensitivity; outParam = (dir == 0 ? 1 : dir); break;
        case 7: outAction = SettingsActions::ToggleBlackOnSilence; break;
        case 8: outAction = SettingsActions::CycleDisplayMode; outParam = (dir == 0 ? 1 : dir); break;
        case 9: outAction = SettingsActions::ToggleAlwaysOnTop; break;
        case 10: outAction = SettingsActions::ToggleEcoMode; break;
        case 11: outAction = SettingsActions::ToggleKeepAwake; break;
        case 12: outAction = SettingsActions::ToggleOsdToast; break;
        case 13: outAction = SettingsActions::RandomizeNow; break;
        default: break;
        }
    }

    void render(OsdRenderer& osd, int viewW, int viewH, const VizConfig& cfg, bool isFullscreen, ID3D11ShaderResourceView* const* thumbSrvs) {
        targets_.clear();
        if (!open) return;

        float scale = std::min({ 0.55f, static_cast<float>(viewW) / 1380.0f, static_cast<float>(viewH) / 990.0f });
        scale = std::clamp(scale, 0.38f, 0.66f);

        float adv = osd.charAdvance(scale);
        float lh = osd.lineHeight(scale);
        float pad = 12.0f * (scale / 0.80f);

        // Windows-style window dimensions (9x5 screenshot grid for up to 45 scenes)
        float cardGap = 6.0f * (scale / 0.80f);
        float cardW = 148.0f * (scale / 0.80f);
        float thumbW = cardW - 10.0f * (scale / 0.80f);
        float thumbH = thumbW * (9.0f / 16.0f);
        float cardFootH = lh + 6.5f * (scale / 0.80f);
        float cardH = 5.0f + thumbH + cardFootH;

        float gridW = static_cast<float>(kGridCols) * cardW + static_cast<float>(kGridCols - 1) * cardGap;
        panelW_ = gridW + pad * 2.0f;

        float titleBarH = lh + 13.0f;
        float secHdrH = lh + 7.0f;
        float gridH = static_cast<float>(kGridRows) * cardH + static_cast<float>(kGridRows - 1) * cardGap;
        float optRowH = lh + 6.5f * (scale / 0.80f);
        float optBlockH = static_cast<float>(kOptRows) * optRowH;
        float footerH = lh + 13.0f;

        panelH_ = titleBarH + pad * 0.50f + secHdrH + gridH + pad * 0.55f + secHdrH + optBlockH + footerH + pad * 0.55f;
        panelX_ = (static_cast<float>(viewW) - panelW_) * 0.5f;
        panelY_ = (static_cast<float>(viewH) - panelH_) * 0.5f;

        // Backdrop scrim
        osd.drawBox(0.0f, 0.0f, static_cast<float>(viewW), static_cast<float>(viewH), 0.0f, 0.0f, 0.01f, 0.45f);

        // Main Windows 11-style dark surface + outer frame
        osd.drawBorderBox(panelX_, panelY_, panelW_, panelH_,
                          0.09f, 0.10f, 0.14f, 0.95f,
                          0.26f, 0.30f, 0.40f, 0.90f);

        // Titlebar strip
        osd.drawBox(panelX_ + 1.0f, panelY_ + 1.0f, panelW_ - 2.0f, titleBarH,
                    0.12f, 0.14f, 0.19f, 0.98f);
        osd.drawBox(panelX_ + 1.0f, panelY_ + titleBarH, panelW_ - 2.0f, 1.0f,
                    0.22f, 0.26f, 0.36f, 0.85f);

        float cx = panelX_ + pad;
        float ty = panelY_ + 8.0f;
        osd.drawText(cx, ty, "LiteViz Settings", 0.96f, 0.97f, 1.0f, 1.0f, scale * 1.06f);
        osd.drawText(cx + 19.5f * adv, ty + 1.0f, "Saved automatically to liteviz.ini", 0.58f, 0.65f, 0.76f, 0.9f, scale * 0.84f);

        // Windows-style top-right Close [X] button
        float closeW = 34.0f * (scale / 0.82f);
        float closeH = titleBarH - 2.0f;
        float closeX = panelX_ + panelW_ - closeW - 1.0f;
        float closeY = panelY_ + 1.0f;
        bool closeHover = isHover(SettingsActions::Close, 0);
        if (closeHover) {
            osd.drawBox(closeX, closeY, closeW, closeH, 0.76f, 0.18f, 0.22f, 0.95f);
        }
        osd.drawText(closeX + (closeW - adv) * 0.5f, closeY + 7.0f, "X",
                     0.96f, 0.96f, 1.0f, 1.0f, scale * 0.95f);
        targets_.push_back({ closeX, closeY, closeW, closeH, SettingsActions::Close, 0, -1 });

        float curY = panelY_ + titleBarH + pad * 0.65f;

        // Section 1: Visualizer Screenshot Grid
        int enabledCount = cfg.enabledAutoCount(kSceneCount);
        char gridHdr[96];
        std::snprintf(gridHdr, sizeof(gridHdr),
                      "VISUALIZERS  (%d/%d in Auto-Cycle)  -  Click image to preview, [x] for Auto",
                      enabledCount, kSceneCount);
        osd.drawText(cx, curY + 2.0f, gridHdr, 0.62f, 0.84f, 1.0f, 1.0f, scale * 0.88f);

        // Quick Auto-Playlist buttons on top-right of grid header
        float btnCurW = 13.5f * adv;
        float btnAllW = 11.5f * adv;
        float btnH = lh + 4.0f;
        float btnCurX = cx + gridW - btnCurW;
        float btnAllX = btnCurX - btnAllW - 8.0f;
        bool allHov = isHover(SettingsActions::SelectAllAuto, 0);
        bool curHov = isHover(SettingsActions::SelectOnlyCurrentAuto, 0);

        osd.drawBorderBox(btnAllX, curY - 1.0f, btnAllW, btnH,
                          allHov ? 0.20f : 0.14f, allHov ? 0.24f : 0.17f, allHov ? 0.34f : 0.24f, 0.95f,
                          0.34f, 0.42f, 0.56f, 0.75f);
        osd.drawText(btnAllX + 0.9f * adv, curY + 1.0f, "Select All", 0.90f, 0.94f, 1.0f, 1.0f, scale * 0.82f);
        targets_.push_back({ btnAllX, curY - 1.0f, btnAllW, btnH, SettingsActions::SelectAllAuto, 0, -1 });

        osd.drawBorderBox(btnCurX, curY - 1.0f, btnCurW, btnH,
                          curHov ? 0.20f : 0.14f, curHov ? 0.24f : 0.17f, curHov ? 0.34f : 0.24f, 0.95f,
                          0.34f, 0.42f, 0.56f, 0.75f);
        osd.drawText(btnCurX + 0.9f * adv, curY + 1.0f, "Only Current", 0.90f, 0.94f, 1.0f, 1.0f, scale * 0.82f);
        targets_.push_back({ btnCurX, curY - 1.0f, btnCurW, btnH, SettingsActions::SelectOnlyCurrentAuto, 0, -1 });

        curY += secHdrH;

        // 6x2 Screenshot Cards
        for (int i = 0; i < kSceneCount; ++i) {
            int col = i % kGridCols;
            int row = i / kGridCols;
            float x = cx + static_cast<float>(col) * (cardW + cardGap);
            float y = curY + static_cast<float>(row) * (cardH + cardGap);

            bool isLive = (cfg.sceneIdx == i);
            bool isSel = (selectedRow == i);
            bool isAuto = cfg.autoScenes[i];
            bool cardHover = isHover(SettingsActions::PreviewScene, i);

            float bgR = isLive ? 0.13f : (cardHover ? 0.15f : 0.12f);
            float bgG = isLive ? 0.18f : (cardHover ? 0.18f : 0.14f);
            float bgB = isLive ? 0.28f : (cardHover ? 0.24f : 0.19f);

            float brR = isLive ? 0.28f : (isSel ? 0.45f : 0.26f);
            float brG = isLive ? 0.62f : (isSel ? 0.72f : 0.30f);
            float brB = isLive ? 0.98f : (isSel ? 0.98f : 0.38f);

            osd.drawBorderBox(x, y, cardW, cardH,
                              bgR, bgG, bgB, 0.96f,
                              brR, brG, brB, (isLive || isSel) ? 0.98f : 0.75f);

            float tx = x + (cardW - thumbW) * 0.5f;
            float imgY = y + 6.0f;
            if (thumbSrvs && thumbSrvs[i]) {
                osd.drawTexturedRect(tx, imgY, thumbW, thumbH, thumbSrvs[i], isAuto || isLive ? 1.0f : 0.55f, false);
            } else {
                osd.drawBox(tx, imgY, thumbW, thumbH, 0.02f, 0.03f, 0.06f, 1.0f);
            }

            // Subtle thumbnail frame
            osd.drawBorderBox(tx, imgY, thumbW, thumbH, 0.0f, 0.0f, 0.0f, 0.0f, 0.30f, 0.35f, 0.46f, 0.65f);

            // LIVE badge on top-left of thumbnail
            if (isLive) {
                float liveW = 5.4f * adv;
                float liveH = lh * 0.85f;
                osd.drawBox(tx + 4.0f, imgY + 4.0f, liveW, liveH, 0.16f, 0.48f, 0.92f, 0.92f);
                osd.drawText(tx + 4.0f + 0.6f * adv, imgY + 4.0f, "LIVE", 1.0f, 1.0f, 1.0f, 1.0f, scale * 0.76f);
            }

            // Card footer: Scene title + clickable [x] Auto checkbox
            float footTextY = imgY + thumbH + 4.5f;
            osd.drawText(tx, footTextY, kScenes[i].name,
                         isLive ? 0.98f : (isAuto ? 0.90f : 0.56f),
                         isLive ? 0.98f : (isAuto ? 0.93f : 0.58f),
                         isLive ? 1.0f  : (isAuto ? 0.98f : 0.65f),
                         1.0f, scale * 0.52f);

            float chkW = 3.8f * adv;
            float chkH = lh * 0.85f;
            float chkX = tx + thumbW - chkW;
            float chkY = footTextY - 1.0f;
            bool chkHover = isHover(SettingsActions::ToggleAutoScene, i);
            osd.drawBorderBox(chkX, chkY, chkW, chkH,
                              isAuto ? (chkHover ? 0.18f : 0.12f) : (chkHover ? 0.22f : 0.14f),
                              isAuto ? (chkHover ? 0.42f : 0.30f) : (chkHover ? 0.24f : 0.16f),
                              isAuto ? (chkHover ? 0.72f : 0.52f) : (chkHover ? 0.30f : 0.20f),
                              0.95f,
                              isAuto ? 0.36f : 0.38f, isAuto ? 0.72f : 0.42f, isAuto ? 1.0f : 0.50f, 0.85f);
            osd.drawText(chkX + 0.55f * adv, footTextY - 1.0f, isAuto ? "[x]" : "[ ]",
                         0.96f, 0.98f, 1.0f, 1.0f, scale * 0.72f);

            // Hit targets: thumbnail/card body previews live; [x] badge toggles Auto-Cycle
            targets_.push_back({ x, y, cardW, cardH - chkH - 4.0f, SettingsActions::PreviewScene, i, i });
            targets_.push_back({ x, chkY, thumbW - chkW, chkH + 4.0f, SettingsActions::PreviewScene, i, i });
            targets_.push_back({ chkX - 2.0f, chkY - 2.0f, chkW + 6.0f, chkH + 6.0f, SettingsActions::ToggleAutoScene, i, i });
        }

        curY += gridH + pad * 0.7f;
        osd.drawBox(cx, curY - 6.0f, gridW, 1.0f, 0.22f, 0.26f, 0.36f, 0.75f);

        // Section 2: Playback & Display Settings (2 Columns x 6 Rows)
        osd.drawText(cx, curY + 2.0f, "PLAYBACK, AUDIO & WINDOW SETTINGS", 0.62f, 0.84f, 1.0f, 1.0f, scale * 0.88f);
        curY += secHdrH;

        float optColGap = 28.0f * (scale / 0.82f);
        float optColW = (gridW - optColGap) * 0.5f;

        auto drawOptRow = [&](int optIdx, const char* label, const char* valStr,
                              SettingsActions::Type action, bool hasStepper) {
            int col = optIdx / kOptRows;
            int row = optIdx % kOptRows;
            int rIdx = kSceneCount + optIdx;
            float rx = cx + static_cast<float>(col) * (optColW + optColGap);
            float ry = curY + static_cast<float>(row) * optRowH;
            bool isSel = (selectedRow == rIdx);

            osd.drawBorderBox(rx, ry, optColW, optRowH - 4.0f,
                              isSel ? 0.16f : 0.12f, isSel ? 0.22f : 0.14f, isSel ? 0.34f : 0.19f, 0.92f,
                              isSel ? 0.35f : 0.22f, isSel ? 0.65f : 0.26f, isSel ? 0.98f : 0.34f, isSel ? 0.95f : 0.65f);

            osd.drawText(rx + 10.0f, ry + 3.0f, label, 0.88f, 0.91f, 0.97f, 1.0f, scale * 0.88f);

            if (hasStepper) {
                float stepW = 2.8f * adv;
                float valW = 7.4f * adv;
                float plusX = rx + optColW - stepW - 6.0f;
                float valX = plusX - valW;
                float minusX = valX - stepW;

                osd.drawBorderBox(minusX, ry + 2.0f, stepW, optRowH - 8.0f, 0.16f, 0.20f, 0.28f, 0.95f, 0.34f, 0.42f, 0.56f, 0.7f);
                osd.drawText(minusX + 0.8f * adv, ry + 3.0f, "-", 0.95f, 0.97f, 1.0f, 1.0f, scale * 0.88f);
                targets_.push_back({ minusX, ry + 2.0f, stepW, optRowH - 8.0f, action, -1, rIdx });

                osd.drawText(valX + 0.7f * adv, ry + 3.0f, valStr, 0.55f, 0.90f, 1.0f, 1.0f, scale * 0.88f);

                osd.drawBorderBox(plusX, ry + 2.0f, stepW, optRowH - 8.0f, 0.16f, 0.20f, 0.28f, 0.95f, 0.34f, 0.42f, 0.56f, 0.7f);
                osd.drawText(plusX + 0.8f * adv, ry + 3.0f, "+", 0.95f, 0.97f, 1.0f, 1.0f, scale * 0.88f);
                targets_.push_back({ plusX, ry + 2.0f, stepW, optRowH - 8.0f, action, 1, rIdx });

                targets_.push_back({ rx, ry, minusX - rx, optRowH - 4.0f, action, 1, rIdx });
            } else {
                float pillW = 12.8f * adv;
                float pillX = rx + optColW - pillW - 6.0f;
                osd.drawBorderBox(pillX, ry + 2.0f, pillW, optRowH - 8.0f,
                                  0.15f, 0.19f, 0.27f, 0.95f,
                                  0.32f, 0.42f, 0.58f, 0.70f);
                osd.drawText(pillX + 0.9f * adv, ry + 3.0f, valStr, 0.60f, 0.92f, 1.0f, 1.0f, scale * 0.84f);
                targets_.push_back({ rx, ry, optColW, optRowH - 4.0f, action, 1, rIdx });
            }
        };

        char bufInt[32], bufSens[32];
        std::snprintf(bufInt, sizeof(bufInt), "%ds", cfg.cycleSeconds);
        std::snprintf(bufSens, sizeof(bufSens), "%.2fx", cfg.sensitivity);
        const char* dispMode = isFullscreen ? "Fullscreen" : (cfg.borderless ? "Borderless" : "Windowed");

        drawOptRow(0,  "Auto-Cycle [A]",      cfg.autoCycle ? "ON" : "OFF",             SettingsActions::ToggleAutoCycle, false);
        drawOptRow(1,  "Random / Shuffle [R]", cfg.shuffle ? "ON" : "OFF",              SettingsActions::ToggleShuffle, false);
        drawOptRow(2,  "Cycle Interval",      bufInt,                                   SettingsActions::StepInterval, true);
        drawOptRow(3,  "Scene Transition",    cfg.fadeTransitions ? "Smooth Fade" : "Instant", SettingsActions::ToggleTransition, false);
        drawOptRow(4,  "Audio Feel [S]",      cfg.smoothMode ? "Chill" : "Punchy",      SettingsActions::ToggleSmoothMode, false);
        drawOptRow(5,  "Auto-Gain (AGC) [G]", cfg.autoGain ? "ON" : "OFF",              SettingsActions::ToggleAutoGain, false);
        drawOptRow(6,  "Sensitivity",         bufSens,                                  SettingsActions::StepSensitivity, true);

        drawOptRow(7,  "When Silent",         cfg.blackOnSilence ? "Fade Black" : "Calm Breath", SettingsActions::ToggleBlackOnSilence, false);
        drawOptRow(8,  "Display Mode [F/B]",  dispMode,                                 SettingsActions::CycleDisplayMode, false);
        drawOptRow(9,  "Always on Top [T]",   cfg.alwaysOnTop ? "ON" : "OFF",           SettingsActions::ToggleAlwaysOnTop, false);
        drawOptRow(10, "Eco Mode 30FPS [E]",  cfg.ecoMode ? "ON" : "OFF",               SettingsActions::ToggleEcoMode, false);
        drawOptRow(11, "Keep Awake [K]",      cfg.keepAwake ? "ON" : "OFF",             SettingsActions::ToggleKeepAwake, false);
        drawOptRow(12, "Scene Switch Toast",  cfg.showOsdToast ? "ON" : "OFF",          SettingsActions::ToggleOsdToast, false);
        drawOptRow(13, "Pick Random Viz Now", "Shuffle!",                               SettingsActions::RandomizeNow, false);

        // Footer
        float footY = panelY_ + panelH_ - pad * 0.55f - lh;
        osd.drawBox(cx, footY - 7.0f, gridW, 1.0f, 0.22f, 0.26f, 0.36f, 0.75f);
        osd.drawText(cx, footY,
                     "Arrows: Navigate   Enter: Preview Viz   Space: Toggle Auto [x]   M/Tab/Esc: Close",
                     0.66f, 0.74f, 0.86f, 0.95f, scale * 0.80f);

        float rstW = 14.5f * adv;
        float rstX = cx + gridW - rstW;
        bool rstHov = isHover(SettingsActions::ResetDefaults, 0);
        osd.drawBorderBox(rstX, footY - 2.0f, rstW, lh + 4.0f,
                          rstHov ? 0.32f : 0.16f, rstHov ? 0.16f : 0.17f, rstHov ? 0.20f : 0.23f, 0.95f,
                          0.45f, 0.42f, 0.52f, 0.75f);
        osd.drawText(rstX + 0.8f * adv, footY, "Reset Defaults", 0.95f, 0.88f, 0.90f, 1.0f, scale * 0.80f);
        targets_.push_back({ rstX, footY - 2.0f, rstW, lh + 4.0f, SettingsActions::ResetDefaults, 0, -1 });
    }

private:
    bool isHover(SettingsActions::Type act, int param) const {
        if (hoverTargetIdx < 0 || hoverTargetIdx >= static_cast<int>(targets_.size())) return false;
        const auto& t = targets_[hoverTargetIdx];
        return t.action == act && t.param == param;
    }

    float panelX_ = 0.0f, panelY_ = 0.0f, panelW_ = 0.0f, panelH_ = 0.0f;
    std::vector<HitTarget> targets_;
};
