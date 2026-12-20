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
        SwitchTab,
        ScrollRows,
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

struct SettingsMenu {
    bool open = false;
    int activeTab = 0; // 0 = Visualizers, 1 = Playback & Settings
    int selectedScene = 0;
    int selectedOpt = 0;
    int scrollRow = 0;
    int hoverTargetIdx = -1;

    static constexpr int kGridCols = 5;
    static constexpr int kVisibleRows = 3;
    static constexpr int kTotalGridRows = (kSceneCount + kGridCols - 1) / kGridCols;
    static constexpr int kMaxScrollRow = (kTotalGridRows > kVisibleRows) ? (kTotalGridRows - kVisibleRows) : 0;

    static constexpr int kOptRows = 7;
    static constexpr int kOptionCount = kOptRows * 2;

    void onOpen(int liveSceneIdx) {
        open = true;
        selectedScene = std::clamp(liveSceneIdx, 0, kSceneCount - 1);
        ensureSceneVisible();
    }

    void setTab(int tab) {
        activeTab = (tab == 1) ? 1 : 0;
        hoverTargetIdx = -1;
    }

    void ensureSceneVisible() {
        int r = selectedScene / kGridCols;
        if (r < scrollRow) scrollRow = r;
        if (r >= scrollRow + kVisibleRows) scrollRow = r - kVisibleRows + 1;
        scrollRow = std::clamp(scrollRow, 0, kMaxScrollRow);
    }

    void scrollBy(int dRows) {
        scrollRow = std::clamp(scrollRow + dRows, 0, kMaxScrollRow);
        if (activeTab == 0) {
            int col = selectedScene % kGridCols;
            int row = selectedScene / kGridCols;
            if (row < scrollRow) row = scrollRow;
            else if (row >= scrollRow + kVisibleRows) row = scrollRow + kVisibleRows - 1;
            selectedScene = std::min(row * kGridCols + col, kSceneCount - 1);
        }
    }

    void moveSelectionVertical(int dy) {
        if (activeTab == 0) {
            int col = selectedScene % kGridCols;
            int row = selectedScene / kGridCols;
            int nextRow = row + dy;
            if (nextRow < 0) nextRow = kTotalGridRows - 1;
            else if (nextRow >= kTotalGridRows) nextRow = 0;
            selectedScene = std::min(nextRow * kGridCols + col, kSceneCount - 1);
            ensureSceneVisible();
        } else {
            int col = selectedOpt / kOptRows;
            int row = selectedOpt % kOptRows;
            int nextRow = row + dy;
            if (nextRow < 0) {
                selectedOpt = (col == 0 ? kOptRows : 0) + (kOptRows - 1);
            } else if (nextRow >= kOptRows) {
                selectedOpt = (col == 0 ? kOptRows : 0);
            } else {
                selectedOpt = col * kOptRows + nextRow;
            }
        }
    }

    bool handleHorizontal(int dx, SettingsActions::Type& outAction, int& outParam) {
        outAction = SettingsActions::None;
        outParam = 0;
        if (activeTab == 0) {
            int col = selectedScene % kGridCols;
            int row = selectedScene / kGridCols;
            int nextCol = ((col + dx) % kGridCols + kGridCols) % kGridCols;
            int cand = row * kGridCols + nextCol;
            if (cand >= kSceneCount) cand = kSceneCount - 1;
            selectedScene = cand;
            ensureSceneVisible();
            return false;
        }
        // Tab 1: steppers adjust value on Left/Right; toggles switch column
        if (selectedOpt == 2 || selectedOpt == 6) {
            getSelectedAction(dx, false, outAction, outParam);
            return true;
        }
        int col = selectedOpt / kOptRows;
        int row = selectedOpt % kOptRows;
        int nextCol = (col + 1) % 2;
        selectedOpt = nextCol * kOptRows + row;
        return false;
    }

    void updateHover(float mx, float my) {
        hoverTargetIdx = -1;
        for (int i = static_cast<int>(targets_.size()) - 1; i >= 0; --i) {
            if (targets_[i].contains(mx, my)) {
                hoverTargetIdx = i;
                if (targets_[i].rowIndex >= 0) {
                    if (activeTab == 0 && targets_[i].rowIndex < kSceneCount) {
                        selectedScene = targets_[i].rowIndex;
                    } else if (activeTab == 1 && targets_[i].rowIndex >= kSceneCount) {
                        selectedOpt = targets_[i].rowIndex - kSceneCount;
                    }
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
        if (activeTab == 0) {
            outAction = spaceOrToggle ? SettingsActions::ToggleAutoScene : SettingsActions::PreviewScene;
            outParam = selectedScene;
            return;
        }
        switch (selectedOpt) {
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

        scrollRow = std::clamp(scrollRow, 0, kMaxScrollRow);

        float scale = std::min(static_cast<float>(viewW) / 1460.0f, static_cast<float>(viewH) / 820.0f);
        scale = std::clamp(scale, 0.72f, 1.12f);
        float u = scale / 0.84f;

        float adv = osd.charAdvance(scale);
        float lh = osd.lineHeight(scale);
        float pad = 16.0f * u;

        float cardGap = 12.0f * u;
        float cardW = 196.0f * u;
        float thumbW = cardW - 14.0f * u;
        float thumbH = thumbW * (9.0f / 16.0f);
        float cardFootH = 42.0f * u;
        float cardH = 7.0f * u + thumbH + 5.0f * u + cardFootH;

        float sbGap = 10.0f * u;
        float sbW = 14.0f * u;
        float gridW = static_cast<float>(kGridCols) * cardW + static_cast<float>(kGridCols - 1) * cardGap;
        float contentW = gridW + sbGap + sbW;
        panelW_ = contentW + pad * 2.0f;

        float titleBarH = 44.0f * u;
        float toolbarH = 34.0f * u;
        float gridH = static_cast<float>(kVisibleRows) * cardH + static_cast<float>(kVisibleRows - 1) * cardGap;
        float footerH = 42.0f * u;

        panelH_ = titleBarH + 10.0f * u + toolbarH + 8.0f * u + gridH + 10.0f * u + footerH + 10.0f * u;
        panelX_ = (static_cast<float>(viewW) - panelW_) * 0.5f;
        panelY_ = (static_cast<float>(viewH) - panelH_) * 0.5f;

        // Backdrop scrim
        osd.drawBox(0.0f, 0.0f, static_cast<float>(viewW), static_cast<float>(viewH), 0.0f, 0.0f, 0.02f, 0.62f);

        // Main Windows 11-style dark surface + crisp border
        osd.drawBorderBox(panelX_, panelY_, panelW_, panelH_,
                          0.08f, 0.09f, 0.13f, 0.96f,
                          0.28f, 0.34f, 0.46f, 0.92f);

        // Titlebar strip
        osd.drawBox(panelX_ + 1.0f, panelY_ + 1.0f, panelW_ - 2.0f, titleBarH,
                    0.11f, 0.13f, 0.18f, 0.99f);
        osd.drawBox(panelX_ + 1.0f, panelY_ + titleBarH, panelW_ - 2.0f, 1.0f,
                    0.24f, 0.28f, 0.40f, 0.90f);

        float cx = panelX_ + pad;
        float titleY = panelY_ + (titleBarH - lh * 1.04f) * 0.5f;
        osd.drawText(cx, titleY, "LiteViz Settings", 0.97f, 0.98f, 1.0f, 1.0f, scale * 1.04f);

        // Header Tab Pills: [ Visualizers (55) ]  [ Playback & Settings ]
        float tabX = cx + 19.0f * adv;
        float tabH = 30.0f * u;
        float tabY = panelY_ + (titleBarH - tabH) * 0.5f;
        auto drawTab = [&](int tabId, const char* label, float w) {
            bool act = (activeTab == tabId);
            bool hov = isHover(SettingsActions::SwitchTab, tabId);
            osd.drawBorderBox(tabX, tabY, w, tabH,
                              act ? 0.18f : (hov ? 0.16f : 0.12f),
                              act ? 0.34f : (hov ? 0.20f : 0.14f),
                              act ? 0.60f : (hov ? 0.28f : 0.19f),
                              0.98f,
                              act ? 0.40f : 0.28f, act ? 0.72f : 0.34f, act ? 1.0f : 0.46f, act ? 0.98f : 0.75f);
            if (act) {
                osd.drawBox(tabX + 8.0f * u, tabY + tabH - 3.0f, w - 16.0f * u, 2.5f, 0.42f, 0.78f, 1.0f, 1.0f);
            }
            float tw = osd.measureWidth(label, scale * 0.88f);
            osd.drawText(tabX + (w - tw) * 0.5f, tabY + (tabH - lh * 0.88f) * 0.5f,
                         label, act ? 1.0f : 0.78f, act ? 1.0f : 0.84f, act ? 1.0f : 0.94f, 1.0f, scale * 0.88f);
            targets_.push_back({ tabX, tabY, w, tabH, SettingsActions::SwitchTab, tabId, -1 });
            tabX += w + 10.0f * u;
        };

        char tab0Lbl[40];
        std::snprintf(tab0Lbl, sizeof(tab0Lbl), "Visualizers (%d)", kSceneCount);
        drawTab(0, tab0Lbl, 18.5f * adv);
        drawTab(1, "Playback & Settings", 21.5f * adv);

        // Right-side auto-save hint & Close [X] button
        float closeW = 42.0f * u;
        float closeH = titleBarH - 2.0f;
        float closeX = panelX_ + panelW_ - closeW - 1.0f;
        float closeY = panelY_ + 1.0f;
        bool closeHover = isHover(SettingsActions::Close, 0);
        if (closeHover) {
            osd.drawBox(closeX, closeY, closeW, closeH, 0.78f, 0.18f, 0.22f, 0.96f);
        }
        osd.drawText(closeX + (closeW - adv) * 0.5f, panelY_ + (titleBarH - lh) * 0.5f, "X",
                     0.98f, 0.98f, 1.0f, 1.0f, scale * 0.98f);
        targets_.push_back({ closeX, closeY, closeW, closeH, SettingsActions::Close, 0, -1 });

        const char* savedHint = "Auto-saved to liteviz.ini";
        float savedW = osd.measureWidth(savedHint, scale * 0.78f);
        if (closeX - savedW - 14.0f * u > tabX) {
            osd.drawText(closeX - savedW - 14.0f * u, panelY_ + (titleBarH - lh * 0.78f) * 0.5f,
                         savedHint, 0.58f, 0.66f, 0.78f, 0.90f, scale * 0.78f);
        }

        float curY = panelY_ + titleBarH + 10.0f * u;

        if (activeTab == 0) {
            renderVisualizersTab(osd, cfg, thumbSrvs, cx, curY, contentW, gridW, sbGap, sbW,
                                 toolbarH, gridH, cardW, cardH, cardGap, thumbW, thumbH,
                                 footerH, scale, u, adv, lh);
        } else {
            renderSettingsTab(osd, cfg, isFullscreen, cx, curY, contentW,
                              toolbarH, gridH, footerH, scale, u, adv, lh);
        }
    }

private:
    std::vector<HitTarget> targets_;
    float panelX_ = 0, panelY_ = 0, panelW_ = 0, panelH_ = 0;

    bool isHover(SettingsActions::Type action, int param) const {
        if (hoverTargetIdx < 0 || hoverTargetIdx >= static_cast<int>(targets_.size())) return false;
        return targets_[hoverTargetIdx].action == action && targets_[hoverTargetIdx].param == param;
    }

    void drawPillButton(OsdRenderer& osd, float x, float y, float w, float h,
                        const char* text, float scale, float textRatio,
                        SettingsActions::Type action, int param, int rowIndex,
                        bool active = false, bool danger = false) {
        bool hov = isHover(action, param);
        float bgR = danger ? (hov ? 0.38f : 0.20f) : (active ? (hov ? 0.22f : 0.16f) : (hov ? 0.20f : 0.14f));
        float bgG = danger ? (hov ? 0.18f : 0.14f) : (active ? (hov ? 0.52f : 0.40f) : (hov ? 0.25f : 0.17f));
        float bgB = danger ? (hov ? 0.22f : 0.18f) : (active ? (hov ? 0.86f : 0.70f) : (hov ? 0.36f : 0.24f));
        float brR = danger ? 0.65f : (active ? 0.42f : 0.34f);
        float brG = danger ? 0.38f : (active ? 0.78f : 0.42f);
        float brB = danger ? 0.44f : (active ? 1.00f : 0.56f);

        osd.drawBorderBox(x, y, w, h, bgR, bgG, bgB, 0.96f, brR, brG, brB, hov ? 0.98f : 0.78f);
        float tw = osd.measureWidth(text, scale * textRatio);
        float th = osd.lineHeight(scale * textRatio);
        osd.drawText(x + (w - tw) * 0.5f, y + (h - th) * 0.5f, text,
                     0.96f, 0.98f, 1.0f, 1.0f, scale * textRatio);
        targets_.push_back({ x, y, w, h, action, param, rowIndex });
    }

    void renderVisualizersTab(OsdRenderer& osd, const VizConfig& cfg, ID3D11ShaderResourceView* const* thumbSrvs,
                              float cx, float curY, float contentW, float gridW, float sbGap, float sbW,
                              float toolbarH, float gridH, float cardW, float cardH, float cardGap,
                              float thumbW, float thumbH, float footerH,
                              float scale, float u, float adv, float lh) {
        int enabledCount = cfg.enabledAutoCount(kSceneCount);
        int firstIdx = scrollRow * kGridCols + 1;
        int lastIdx = std::min((scrollRow + kVisibleRows) * kGridCols, kSceneCount);

        char hdrBuf[112];
        std::snprintf(hdrBuf, sizeof(hdrBuf),
                      "Showing %d-%d of %d   |   %d/%d in Auto-Cycle",
                      firstIdx, lastIdx, kSceneCount, enabledCount, kSceneCount);
        osd.drawText(cx, curY + (toolbarH - lh * 0.88f) * 0.5f,
                     hdrBuf, 0.70f, 0.86f, 1.0f, 1.0f, scale * 0.88f);

        // Right-aligned toolbar buttons: [ < Prev ] [ Next > ]   [ Select All ] [ Only Current ]
        float btnH = 28.0f * u;
        float btnY = curY + (toolbarH - btnH) * 0.5f;
        float bx = cx + contentW;

        float btnCurW = 14.2f * adv;
        bx -= btnCurW;
        drawPillButton(osd, bx, btnY, btnCurW, btnH, "Only Current", scale, 0.82f,
                       SettingsActions::SelectOnlyCurrentAuto, 0, -1);

        float btnAllW = 12.2f * adv;
        bx -= (btnAllW + 8.0f * u);
        drawPillButton(osd, bx, btnY, btnAllW, btnH, "Select All", scale, 0.82f,
                       SettingsActions::SelectAllAuto, 0, -1);

        float btnNextW = 9.5f * adv;
        bx -= (btnNextW + 14.0f * u);
        drawPillButton(osd, bx, btnY, btnNextW, btnH, "Next >", scale, 0.82f,
                       SettingsActions::ScrollRows, 3, -1, scrollRow < kMaxScrollRow);

        float btnPrevW = 9.5f * adv;
        bx -= (btnPrevW + 6.0f * u);
        drawPillButton(osd, bx, btnY, btnPrevW, btnH, "< Prev", scale, 0.82f,
                       SettingsActions::ScrollRows, -3, -1, scrollRow > 0);

        curY += toolbarH + 8.0f * u;

        // 5x3 visible cards
        for (int vr = 0; vr < kVisibleRows; ++vr) {
            int rowIdx = scrollRow + vr;
            if (rowIdx >= kTotalGridRows) break;
            for (int col = 0; col < kGridCols; ++col) {
                int i = rowIdx * kGridCols + col;
                if (i >= kSceneCount) break;

                float x = cx + static_cast<float>(col) * (cardW + cardGap);
                float y = curY + static_cast<float>(vr) * (cardH + cardGap);

                bool isLive = (cfg.sceneIdx == i);
                bool isSel = (selectedScene == i);
                bool isAuto = cfg.autoScenes[i];
                bool cardHover = isHover(SettingsActions::PreviewScene, i);

                float bgR = isLive ? 0.12f : (cardHover ? 0.15f : 0.11f);
                float bgG = isLive ? 0.19f : (cardHover ? 0.19f : 0.13f);
                float bgB = isLive ? 0.30f : (cardHover ? 0.26f : 0.18f);

                float brR = isLive ? 0.30f : (isSel ? 0.45f : 0.24f);
                float brG = isLive ? 0.68f : (isSel ? 0.74f : 0.28f);
                float brB = isLive ? 1.00f : (isSel ? 1.00f : 0.36f);

                osd.drawBorderBox(x, y, cardW, cardH,
                                  bgR, bgG, bgB, 0.97f,
                                  brR, brG, brB, (isLive || isSel) ? 0.98f : 0.72f);

                float tx = x + (cardW - thumbW) * 0.5f;
                float imgY = y + 7.0f * u;
                if (thumbSrvs && thumbSrvs[i]) {
                    osd.drawTexturedRect(tx, imgY, thumbW, thumbH, thumbSrvs[i], isAuto || isLive ? 1.0f : 0.52f, false);
                } else {
                    osd.drawBox(tx, imgY, thumbW, thumbH, 0.02f, 0.03f, 0.06f, 1.0f);
                }
                osd.drawBorderBox(tx, imgY, thumbW, thumbH, 0.0f, 0.0f, 0.0f, 0.0f, 0.32f, 0.38f, 0.50f, 0.70f);

                if (isLive) {
                    float liveW = 5.4f * adv;
                    float liveH = 18.0f * u;
                    osd.drawBox(tx + 5.0f * u, imgY + 5.0f * u, liveW, liveH, 0.15f, 0.50f, 0.96f, 0.95f);
                    osd.drawText(tx + 5.0f * u + 0.65f * adv, imgY + 6.0f * u, "LIVE",
                                 1.0f, 1.0f, 1.0f, 1.0f, scale * 0.76f);
                }

                // Line 1: Crisp full-width scene name (up to ~24 chars cleanly)
                float line1Y = imgY + thumbH + 5.0f * u;
                osd.drawText(tx, line1Y, kScenes[i].name,
                             isLive ? 1.00f : (isAuto ? 0.94f : 0.60f),
                             isLive ? 1.00f : (isAuto ? 0.96f : 0.63f),
                             isLive ? 1.00f : (isAuto ? 1.00f : 0.70f),
                             1.0f, scale * 0.78f);

                // Line 2: Scene # + big clickable [x] Auto pill
                float line2Y = line1Y + 19.0f * u;
                char numBuf[24];
                std::snprintf(numBuf, sizeof(numBuf), "#%d", i + 1);
                osd.drawText(tx, line2Y + 2.0f * u, numBuf, 0.58f, 0.66f, 0.78f, 0.95f, scale * 0.72f);

                float chkW = 8.4f * adv;
                float chkH = 20.0f * u;
                float chkX = tx + thumbW - chkW;
                bool chkHov = isHover(SettingsActions::ToggleAutoScene, i);
                osd.drawBorderBox(chkX, line2Y, chkW, chkH,
                                  isAuto ? (chkHov ? 0.20f : 0.13f) : (chkHov ? 0.24f : 0.14f),
                                  isAuto ? (chkHov ? 0.46f : 0.34f) : (chkHov ? 0.26f : 0.16f),
                                  isAuto ? (chkHov ? 0.78f : 0.58f) : (chkHov ? 0.32f : 0.20f),
                                  0.96f,
                                  isAuto ? 0.38f : 0.38f, isAuto ? 0.74f : 0.42f, isAuto ? 1.00f : 0.52f, 0.88f);
                const char* autoLbl = isAuto ? "[x] Auto" : "[ ] Skip";
                float aw = osd.measureWidth(autoLbl, scale * 0.72f);
                osd.drawText(chkX + (chkW - aw) * 0.5f, line2Y + 2.0f * u, autoLbl,
                             isAuto ? 0.96f : 0.72f, isAuto ? 0.98f : 0.74f, isAuto ? 1.0f : 0.80f, 1.0f, scale * 0.72f);

                // Hit targets: card top/name previews live; [x] Auto toggles Auto-Cycle
                targets_.push_back({ x, y, cardW, line2Y - y, SettingsActions::PreviewScene, i, i });
                targets_.push_back({ x, line2Y, chkX - x, chkH + 4.0f * u, SettingsActions::PreviewScene, i, i });
                targets_.push_back({ chkX - 2.0f, line2Y - 2.0f, chkW + 4.0f, chkH + 4.0f, SettingsActions::ToggleAutoScene, i, i });
            }
        }

        // Right-edge scrollbar track + clickable Up/Down half regions
        float sbX = cx + gridW + sbGap;
        osd.drawBorderBox(sbX, curY, sbW, gridH,
                          0.06f, 0.07f, 0.10f, 0.92f,
                          0.20f, 0.24f, 0.34f, 0.75f);
        if (kMaxScrollRow > 0) {
            float thumbFrac = static_cast<float>(kVisibleRows) / static_cast<float>(kTotalGridRows);
            float trackH = gridH - 4.0f;
            float barH = std::max(28.0f * u, trackH * thumbFrac);
            float barY = curY + 2.0f + (trackH - barH) * (static_cast<float>(scrollRow) / static_cast<float>(kMaxScrollRow));
            osd.drawBorderBox(sbX + 2.0f, barY, sbW - 4.0f, barH,
                              0.26f, 0.44f, 0.72f, 0.92f,
                              0.44f, 0.72f, 1.00f, 0.95f);
            targets_.push_back({ sbX, curY, sbW, barY - curY, SettingsActions::ScrollRows, -1, -1 });
            targets_.push_back({ sbX, barY + barH, sbW, (curY + gridH) - (barY + barH), SettingsActions::ScrollRows, 1, -1 });
        }

        // Bottom bar: instructions + quick playback controls
        curY += gridH + 10.0f * u;
        osd.drawBox(cx, curY - 4.0f, contentW, 1.0f, 0.22f, 0.26f, 0.36f, 0.80f);

        float footBtnH = 30.0f * u;
        float footBtnY = curY + (footerH - footBtnH) * 0.5f;
        osd.drawText(cx, curY + (footerH - lh * 0.76f) * 0.5f,
                     "Wheel / PgUp-PgDn: Scroll   Click: Preview   Space: Auto",
                     0.66f, 0.74f, 0.86f, 0.95f, scale * 0.76f);

        float rx = cx + contentW;
        float moreW = 14.5f * adv;
        rx -= moreW;
        drawPillButton(osd, rx, footBtnY, moreW, footBtnH, "Settings ->", scale, 0.80f,
                       SettingsActions::SwitchTab, 1, -1);

        float randW = 13.0f * adv;
        rx -= (randW + 8.0f * u);
        drawPillButton(osd, rx, footBtnY, randW, footBtnH, "Random Viz!", scale, 0.80f,
                       SettingsActions::RandomizeNow, 0, -1, true);

        float shufW = 13.5f * adv;
        rx -= (shufW + 8.0f * u);
        char shufLbl[24];
        std::snprintf(shufLbl, sizeof(shufLbl), "Shuffle: %s", cfg.shuffle ? "ON" : "OFF");
        drawPillButton(osd, rx, footBtnY, shufW, footBtnH, shufLbl, scale, 0.80f,
                       SettingsActions::ToggleShuffle, 0, -1, cfg.shuffle);

        float autoW = 11.5f * adv;
        rx -= (autoW + 8.0f * u);
        char autoLbl[24];
        std::snprintf(autoLbl, sizeof(autoLbl), "Auto: %s", cfg.autoCycle ? "ON" : "OFF");
        drawPillButton(osd, rx, footBtnY, autoW, footBtnH, autoLbl, scale, 0.80f,
                       SettingsActions::ToggleAutoCycle, 0, -1, cfg.autoCycle);
    }

    void renderSettingsTab(OsdRenderer& osd, const VizConfig& cfg, bool isFullscreen,
                           float cx, float curY, float contentW,
                           float toolbarH, float gridH, float footerH,
                           float scale, float u, float adv, float lh) {
        osd.drawText(cx, curY + (toolbarH - lh * 0.88f) * 0.5f,
                     "PLAYBACK, AUDIO & WINDOW CONTROLS", 0.70f, 0.86f, 1.0f, 1.0f, scale * 0.88f);
        curY += toolbarH + 8.0f * u;

        float colGap = 20.0f * u;
        float colW = (contentW - colGap) * 0.5f;
        float rowH = gridH / static_cast<float>(kOptRows);

        auto drawOptCard = [&](int optIdx, const char* title, const char* desc, const char* valStr,
                               SettingsActions::Type action, bool hasStepper, bool isOn = false) {
            int col = optIdx / kOptRows;
            int row = optIdx % kOptRows;
            int rIdx = kSceneCount + optIdx;
            float rx = cx + static_cast<float>(col) * (colW + colGap);
            float ry = curY + static_cast<float>(row) * rowH;
            float cardH = rowH - 7.0f * u;
            bool isSel = (selectedOpt == optIdx);

            osd.drawBorderBox(rx, ry, colW, cardH,
                              isSel ? 0.14f : 0.11f, isSel ? 0.20f : 0.13f, isSel ? 0.30f : 0.18f, 0.96f,
                              isSel ? 0.38f : 0.24f, isSel ? 0.68f : 0.28f, isSel ? 1.00f : 0.38f, isSel ? 0.98f : 0.72f);

            float textY = ry + (cardH - lh * 1.56f) * 0.5f;
            osd.drawText(rx + 14.0f * u, textY, title, 0.94f, 0.96f, 1.0f, 1.0f, scale * 0.88f);
            osd.drawText(rx + 14.0f * u, textY + lh * 0.92f, desc, 0.58f, 0.66f, 0.78f, 0.95f, scale * 0.70f);

            float ctrlH = 30.0f * u;
            float ctrlY = ry + (cardH - ctrlH) * 0.5f;

            if (hasStepper) {
                float stepW = 34.0f * u;
                float valW = 78.0f * u;
                float plusX = rx + colW - stepW - 12.0f * u;
                float valX = plusX - valW;
                float minusX = valX - stepW;

                drawPillButton(osd, minusX, ctrlY, stepW, ctrlH, "-", scale, 0.95f, action, -1, rIdx);
                float vw = osd.measureWidth(valStr, scale * 0.88f);
                osd.drawText(valX + (valW - vw) * 0.5f, ctrlY + (ctrlH - lh * 0.88f) * 0.5f,
                             valStr, 0.62f, 0.92f, 1.0f, 1.0f, scale * 0.88f);
                drawPillButton(osd, plusX, ctrlY, stepW, ctrlH, "+", scale, 0.95f, action, 1, rIdx);
                targets_.push_back({ rx, ry, minusX - rx, cardH, action, 1, rIdx });
            } else {
                float pillW = 132.0f * u;
                float pillX = rx + colW - pillW - 12.0f * u;
                drawPillButton(osd, pillX, ctrlY, pillW, ctrlH, valStr, scale, 0.84f, action, 1, rIdx, isOn);
                targets_.push_back({ rx, ry, pillX - rx, cardH, action, 1, rIdx });
            }
        };

        char bufInt[32], bufSens[32];
        std::snprintf(bufInt, sizeof(bufInt), "%ds", cfg.cycleSeconds);
        std::snprintf(bufSens, sizeof(bufSens), "%.2fx", cfg.sensitivity);
        const char* dispMode = isFullscreen ? "Fullscreen" : (cfg.borderless ? "Borderless" : "Windowed");

        drawOptCard(0,  "Auto-Cycle [A]",       "Switch visualizers automatically on timer",  cfg.autoCycle ? "ON" : "OFF",             SettingsActions::ToggleAutoCycle, false, cfg.autoCycle);
        drawOptCard(1,  "Random / Shuffle [R]", "Pick random enabled scene instead of order", cfg.shuffle ? "ON" : "OFF",               SettingsActions::ToggleShuffle, false, cfg.shuffle);
        drawOptCard(2,  "Cycle Interval",       "Seconds between automatic scene changes",    bufInt,                                   SettingsActions::StepInterval, true);
        drawOptCard(3,  "Scene Transition",     "Crossfade smoothly or switch instantly",     cfg.fadeTransitions ? "Smooth Fade" : "Instant", SettingsActions::ToggleTransition, false, cfg.fadeTransitions);
        drawOptCard(4,  "Audio Feel [S]",       "Snappy beat punch vs relaxed ambient drift", cfg.smoothMode ? "Chill" : "Punchy",      SettingsActions::ToggleSmoothMode, false);
        drawOptCard(5,  "Auto-Gain (AGC) [G]",  "Normalize quiet and loud tracks smoothly",   cfg.autoGain ? "ON" : "OFF",              SettingsActions::ToggleAutoGain, false, cfg.autoGain);
        drawOptCard(6,  "Sensitivity",          "Manual audio reactivity multiplier",         bufSens,                                  SettingsActions::StepSensitivity, true);

        drawOptCard(7,  "When Silent",          "Visual behavior when no audio is playing",   cfg.blackOnSilence ? "Fade Black" : "Calm Breath", SettingsActions::ToggleBlackOnSilence, false);
        drawOptCard(8,  "Display Mode [F/B]",   "Cycle Windowed, Borderless, and Fullscreen", dispMode,                                 SettingsActions::CycleDisplayMode, false);
        drawOptCard(9,  "Always on Top [T]",    "Keep visualizer window above other windows", cfg.alwaysOnTop ? "ON" : "OFF",           SettingsActions::ToggleAlwaysOnTop, false, cfg.alwaysOnTop);
        drawOptCard(10, "Eco Mode 30FPS [E]",   "Cap frame rate at 30 FPS for idle playback", cfg.ecoMode ? "ON" : "OFF",               SettingsActions::ToggleEcoMode, false, cfg.ecoMode);
        drawOptCard(11, "Keep Awake [K]",       "Prevent display sleep while running",        cfg.keepAwake ? "ON" : "OFF",             SettingsActions::ToggleKeepAwake, false, cfg.keepAwake);
        drawOptCard(12, "Scene Switch Toast",   "Show scene name briefly on scene change",    cfg.showOsdToast ? "ON" : "OFF",          SettingsActions::ToggleOsdToast, false, cfg.showOsdToast);
        drawOptCard(13, "Pick Random Viz Now",  "Jump immediately to a random visualizer",    "Shuffle!",                               SettingsActions::RandomizeNow, false, true);

        // Footer
        curY += gridH + 10.0f * u;
        osd.drawBox(cx, curY - 4.0f, contentW, 1.0f, 0.22f, 0.26f, 0.36f, 0.80f);

        float footBtnH = 30.0f * u;
        float footBtnY = curY + (footerH - footBtnH) * 0.5f;
        drawPillButton(osd, cx, footBtnY, 16.5f * adv, footBtnH, "<- Visualizers", scale, 0.82f,
                       SettingsActions::SwitchTab, 0, -1);

        osd.drawText(cx + 18.5f * adv, curY + (footerH - lh * 0.78f) * 0.5f,
                     "Arrows: Navigate   Enter/Space: Toggle/Step   M/Tab/Esc: Close",
                     0.66f, 0.74f, 0.86f, 0.95f, scale * 0.78f);

        float rstW = 16.0f * adv;
        drawPillButton(osd, cx + contentW - rstW, footBtnY, rstW, footBtnH, "Reset Defaults", scale, 0.82f,
                       SettingsActions::ResetDefaults, 0, -1, false, true);
    }
};
