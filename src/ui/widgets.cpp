// Freedom DJ - GPL-3.0-or-later
#define NOMINMAX
#include "ui/widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace fdj::ui {

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kAngleMin = kPi * 0.75f;  // 135 deg (bottom-left)
constexpr float kAngleMax = kPi * 2.25f;  // 405 deg (bottom-right)
}

bool RotaryKnob(const char* id, const char* label, float* value, float minV, float maxV,
                float defaultV, float radius, ImU32 accentCol, bool bipolar, bool killed) {
    ImGui::BeginGroup();
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float diam = radius * 2.0f;
    ImVec2 center(p0.x + radius, p0.y + radius);

    ImGui::InvisibleButton(id, ImVec2(diam, diam));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool changed = false;

    if (active && ImGui::GetIO().MouseDelta.y != 0.0f) {
        float speed = (maxV - minV) / 150.0f;
        if (ImGui::GetIO().KeyShift) speed *= 0.25f;
        *value = std::clamp(*value - ImGui::GetIO().MouseDelta.y * speed, minV, maxV);
        changed = true;
    }
    if ((hovered && ImGui::IsMouseDoubleClicked(0)) || ImGui::IsItemClicked(1)) {
        *value = defaultV;
        changed = true;
    }

    float t = std::clamp((*value - minV) / (maxV - minV), 0.0f, 1.0f);
    float angle = kAngleMin + t * (kAngleMax - kAngleMin);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Outer recessed ring
    dl->AddCircleFilled(center, radius, IM_COL32(20, 22, 25, 255), 32);

    // Background arc
    dl->PathArcTo(center, radius - 2.0f, kAngleMin, kAngleMax, 28);
    dl->PathStroke(IM_COL32(55, 58, 65, 255), 0, 2.5f);

    // Active value arc
    ImU32 arcCol = killed ? IM_COL32(180, 40, 45, 255) : accentCol;
    if (bipolar) {
        float midA = (kAngleMin + kAngleMax) * 0.5f;
        float a0 = std::min(midA, angle), a1 = std::max(midA, angle);
        if (a1 - a0 > 0.02f) {
            dl->PathArcTo(center, radius - 2.0f, a0, a1, 20);
            dl->PathStroke(arcCol, 0, 2.8f);
        }
    } else if (t > 0.01f) {
        dl->PathArcTo(center, radius - 2.0f, kAngleMin, angle, 24);
        dl->PathStroke(arcCol, 0, 2.8f);
    }

    // Knob body (matte dark gradient look via concentric circles)
    float bodyR = radius * 0.76f;
    dl->AddCircleFilled(ImVec2(center.x, center.y + 1.5f), bodyR, IM_COL32(8, 9, 11, 220), 28);
    dl->AddCircleFilled(center, bodyR, hovered || active ? IM_COL32(56, 60, 68, 255) : IM_COL32(44, 47, 53, 255), 28);
    dl->AddCircle(center, bodyR, IM_COL32(78, 82, 92, 200), 28, 1.0f);
    dl->AddCircleFilled(center, bodyR * 0.78f, IM_COL32(34, 37, 42, 255), 24);

    // Pointer notch
    float ca = std::cos(angle), sa = std::sin(angle);
    dl->AddLine(ImVec2(center.x + ca * (bodyR * 0.25f), center.y + sa * (bodyR * 0.25f)),
                ImVec2(center.x + ca * (bodyR * 0.90f), center.y + sa * (bodyR * 0.90f)),
                killed ? IM_COL32(255, 70, 70, 255) : IM_COL32(235, 240, 248, 255), 2.2f);

    if (label && label[0]) {
        ImVec2 ts = ImGui::CalcTextSize(label);
        dl->AddText(ImVec2(center.x - ts.x * 0.5f, p0.y + diam + 2.0f),
                    killed ? IM_COL32(255, 85, 85, 255) : IM_COL32(155, 162, 174, 255), label);
        ImGui::Dummy(ImVec2(diam, ts.y + 3.0f));
    }

    if (hovered || active) {
        ImGui::SetTooltip("%s: %.2f (right-click: reset)", label ? label : "", *value);
    }
    ImGui::EndGroup();
    return changed;
}

bool VerticalFader(const char* id, float* value, float minV, float maxV, float defaultV,
                   float width, float height, ImU32 trackCol, bool centerZero) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImGui::InvisibleButton(id, ImVec2(width, height));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool changed = false;

    const float capH = 18.0f;
    const float usableH = height - capH;

    if (active) {
        float my = ImGui::GetIO().MousePos.y;
        float t = 1.0f - std::clamp((my - (p0.y + capH * 0.5f)) / usableH, 0.0f, 1.0f);
        *value = minV + t * (maxV - minV);
        changed = true;
    }
    if ((hovered && ImGui::IsMouseDoubleClicked(0)) || ImGui::IsItemClicked(1)) {
        *value = defaultV;
        changed = true;
    }

    float t = std::clamp((*value - minV) / (maxV - minV), 0.0f, 1.0f);
    float cx = (p0.x + p1.x) * 0.5f;
    float cy = p1.y - capH * 0.5f - t * usableH;

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Recessed housing
    dl->AddRectFilled(p0, p1, IM_COL32(26, 28, 32, 255), 3.0f);
    dl->AddRect(p0, p1, IM_COL32(48, 52, 60, 255), 3.0f);

    // Tick marks on sides
    for (int i = 0; i <= 8; ++i) {
        float ty = p0.y + capH * 0.5f + usableH * (float(i) / 8.0f);
        bool major = (i == 0 || i == 4 || i == 8);
        float len = major ? 5.0f : 3.0f;
        ImU32 tc = major ? IM_COL32(115, 122, 134, 180) : IM_COL32(75, 80, 90, 140);
        dl->AddLine(ImVec2(p0.x + 3, ty), ImVec2(p0.x + 3 + len, ty), tc);
        dl->AddLine(ImVec2(p1.x - 3 - len, ty), ImVec2(p1.x - 3, ty), tc);
    }

    // Center slot
    float slotTop = p0.y + capH * 0.5f;
    float slotBot = p1.y - capH * 0.5f;
    dl->AddRectFilled(ImVec2(cx - 2.5f, slotTop), ImVec2(cx + 2.5f, slotBot), IM_COL32(10, 11, 13, 255), 2.0f);

    // Colored glow fill inside slot
    if (centerZero) {
        float midY = (slotTop + slotBot) * 0.5f;
        dl->AddRectFilled(ImVec2(cx - 1.5f, std::min(midY, cy)), ImVec2(cx + 1.5f, std::max(midY, cy)), trackCol, 1.0f);
    } else {
        dl->AddRectFilled(ImVec2(cx - 1.5f, cy), ImVec2(cx + 1.5f, slotBot), trackCol, 1.0f);
    }

    // Hardware fader cap
    float capW = width - 6.0f;
    ImVec2 c0(cx - capW * 0.5f, cy - capH * 0.5f);
    ImVec2 c1(cx + capW * 0.5f, cy + capH * 0.5f);
    dl->AddRectFilled(ImVec2(c0.x, c0.y + 2), ImVec2(c1.x, c1.y + 2), IM_COL32(0, 0, 0, 160), 2.0f);
    dl->AddRectFilled(c0, c1, hovered || active ? IM_COL32(78, 84, 94, 255) : IM_COL32(60, 64, 72, 255), 2.0f);
    dl->AddRect(c0, c1, IM_COL32(105, 112, 124, 220), 2.0f);
    // White center line on cap
    dl->AddLine(ImVec2(c0.x + 2, cy), ImVec2(c1.x - 2, cy), IM_COL32(235, 240, 248, 255), 2.0f);

    return changed;
}

bool HorizontalCrossfader(const char* id, float* value, float width, float height,
                          ImU32 colA, ImU32 colB) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + width, p0.y + height);
    ImGui::InvisibleButton(id, ImVec2(width, height));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();
    bool changed = false;

    const float capW = 18.0f;
    const float usableW = width - capW - 32.0f;
    const float slotL = p0.x + 16.0f + capW * 0.5f;
    const float slotR = p1.x - 16.0f - capW * 0.5f;

    if (active) {
        float mx = ImGui::GetIO().MousePos.x;
        *value = std::clamp((mx - slotL) / (slotR - slotL), 0.0f, 1.0f);
        changed = true;
    }
    if ((hovered && ImGui::IsMouseDoubleClicked(0)) || ImGui::IsItemClicked(1)) {
        *value = 0.5f;
        changed = true;
    }

    float cy = (p0.y + p1.y) * 0.5f;
    float cx = slotL + std::clamp(*value, 0.0f, 1.0f) * usableW;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p0, p1, IM_COL32(28, 30, 35, 255), 4.0f);
    dl->AddRect(p0, p1, IM_COL32(48, 52, 60, 255), 4.0f);

    // A / B labels
    dl->AddText(ImVec2(p0.x + 6, cy - 7), IM_COL32(150, 158, 170, 220), "A");
    dl->AddText(ImVec2(p1.x - 14, cy - 7), IM_COL32(150, 158, 170, 220), "B");

    // Slot + colored rails
    dl->AddRectFilled(ImVec2(slotL - 4, cy - 3), ImVec2(slotR + 4, cy + 3), IM_COL32(12, 13, 16, 255), 2.0f);
    dl->AddRectFilled(ImVec2(slotL - 2, cy - 1.5f), ImVec2(cx, cy + 1.5f), colA, 1.0f);
    dl->AddRectFilled(ImVec2(cx, cy - 1.5f), ImVec2(slotR + 2, cy + 1.5f), colB, 1.0f);

    // Center detent tick
    float midX = (slotL + slotR) * 0.5f;
    dl->AddLine(ImVec2(midX, p0.y + 3), ImVec2(midX, p0.y + 7), IM_COL32(120, 128, 140, 180));
    dl->AddLine(ImVec2(midX, p1.y - 7), ImVec2(midX, p1.y - 3), IM_COL32(120, 128, 140, 180));

    // Metallic cap
    float capH = height - 8.0f;
    ImVec2 c0(cx - capW * 0.5f, cy - capH * 0.5f);
    ImVec2 c1(cx + capW * 0.5f, cy + capH * 0.5f);
    dl->AddRectFilled(c0, c1, hovered || active ? IM_COL32(82, 88, 98, 255) : IM_COL32(62, 66, 74, 255), 2.0f);
    dl->AddRect(c0, c1, IM_COL32(110, 118, 130, 220), 2.0f);
    dl->AddLine(ImVec2(cx, c0.y + 2), ImVec2(cx, c1.y - 2), IM_COL32(235, 240, 248, 255), 2.0f);

    return changed;
}

float JogWheel(const char* id, float radius, double angleRad, bool playing, ImU32 accentCol,
               const char* centerLabel, double bpm, ImTextureID videoTex) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    float diam = radius * 2.0f;
    ImVec2 center(p0.x + radius, p0.y + radius);

    ImGui::InvisibleButton(id, ImVec2(diam, diam));
    bool hovered = ImGui::IsItemHovered();
    bool active = ImGui::IsItemActive();

    float scrubSec = 0.0f;
    if (active) {
        ImVec2 delta = ImGui::GetIO().MouseDelta;
        scrubSec = (delta.x + delta.y * 0.5f) * 0.015f;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Drop shadow & recessed base
    dl->AddCircleFilled(ImVec2(center.x, center.y + 3.0f), radius + 1.0f, IM_COL32(6, 7, 9, 210), 64);
    dl->AddCircleFilled(center, radius, IM_COL32(18, 20, 24, 255), 64);
    dl->AddCircle(center, radius, active ? accentCol : IM_COL32(62, 66, 75, 255), 64, active ? 2.0f : 1.2f);

    // Outer stroboscope dots (classic Technics/VirtualDJ platter look)
    const int dots = 60;
    float dotR = radius * 0.92f;
    for (int i = 0; i < dots; ++i) {
        float a = float(angleRad) + (float(i) / dots) * 2.0f * kPi;
        ImVec2 dp(center.x + std::cos(a) * dotR, center.y + std::sin(a) * dotR);
        bool major = (i % 5 == 0);
        dl->AddCircleFilled(dp, major ? 1.8f : 1.1f,
                            major ? IM_COL32(185, 192, 204, 210) : IM_COL32(110, 116, 128, 160), 6);
    }

    // Main vinyl surface (or live circular video platter!)
    float vinylR = radius * 0.84f;
    float labelR = radius * 0.42f;
    if (videoTex) {
        // Draw circular video disc inside the platter (center-cropped square UVs for 16:9 video)
        ImVec2 vp0(center.x - vinylR, center.y - vinylR);
        ImVec2 vp1(center.x + vinylR, center.y + vinylR);
        dl->AddImageRounded(videoTex, vp0, vp1, ImVec2(0.18f, 0.0f), ImVec2(0.82f, 1.0f),
                            IM_COL32(255, 255, 255, 255), vinylR);
        dl->AddCircle(center, vinylR, playing ? accentCol : IM_COL32(90, 96, 108, 220), 64, playing ? 2.5f : 1.5f);
        // Subtle vinyl center hole + spinning marker
        float a = float(angleRad);
        float ca = std::cos(a), sa = std::sin(a);
        dl->AddLine(ImVec2(center.x + ca * 14.0f, center.y + sa * 14.0f),
                    ImVec2(center.x + ca * (vinylR - 3.0f), center.y + sa * (vinylR - 3.0f)),
                    IM_COL32(255, 255, 255, 190), 2.2f);
        dl->AddCircleFilled(center, 11.0f, IM_COL32(24, 26, 30, 210), 24);
        dl->AddCircle(center, 11.0f, IM_COL32(180, 186, 198, 200), 24, 1.0f);
        dl->AddCircleFilled(center, 3.0f, IM_COL32(220, 225, 235, 255), 12);
    } else {
        dl->AddCircleFilled(center, vinylR, IM_COL32(22, 24, 28, 255), 64);

        // Subtle concentric vinyl grooves
        for (int g = 1; g <= 7; ++g) {
            float gr = vinylR * (0.46f + 0.072f * g);
            dl->AddCircle(center, gr, IM_COL32(36, 39, 46, 180), 48, 1.0f);
        }

        // Accent playback ring around center label
        dl->AddCircle(center, labelR + 3.0f, playing ? accentCol : IM_COL32(68, 72, 82, 200), 48, playing ? 2.5f : 1.5f);

        // Spinning vinyl position marker line (white/accent)
        float a = float(angleRad);
        float ca = std::cos(a), sa = std::sin(a);
        dl->AddLine(ImVec2(center.x + ca * (labelR + 4.0f), center.y + sa * (labelR + 4.0f)),
                    ImVec2(center.x + ca * (vinylR - 3.0f), center.y + sa * (vinylR - 3.0f)),
                    IM_COL32(240, 245, 255, 235), 2.8f);

        // Center label disc
        dl->AddCircleFilled(center, labelR, IM_COL32(30, 33, 39, 255), 40);
        dl->AddCircle(center, labelR, IM_COL32(72, 76, 86, 220), 40, 1.2f);
        // Spindle dot
        dl->AddCircleFilled(center, 3.0f, IM_COL32(150, 156, 168, 255), 12);

        // Center brand text ("FREEDOM DJ") + BPM
        if (centerLabel && centerLabel[0]) {
            ImVec2 ts = ImGui::CalcTextSize(centerLabel);
            dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y - 5.0f),
                        IM_COL32(215, 222, 234, 230), centerLabel);
        }
        if (bpm > 0.0) {
            char bbuf[24];
            std::snprintf(bbuf, sizeof(bbuf), "%.1f BPM", bpm);
            ImVec2 ts = ImGui::CalcTextSize(bbuf);
            dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y + 6.0f), accentCol, bbuf);
        }
    }

    // Minimal turntable tonearm pivot at top-right corner
    ImVec2 pivot(center.x + radius * 0.86f, center.y - radius * 0.72f);
    dl->AddCircleFilled(pivot, 10.0f, IM_COL32(36, 39, 45, 255), 20);
    dl->AddCircle(pivot, 10.0f, IM_COL32(82, 88, 98, 255), 20, 1.2f);
    dl->AddCircleFilled(pivot, 4.0f, IM_COL32(120, 126, 138, 255), 12);
    float armEndA = playing ? 1.82f : 1.56f;
    ImVec2 armEnd(pivot.x + std::cos(armEndA) * (radius * 0.92f),
                  pivot.y + std::sin(armEndA) * (radius * 0.92f));
    dl->AddLine(pivot, armEnd, IM_COL32(145, 152, 164, 230), 3.0f);
    dl->AddCircleFilled(armEnd, 3.5f, IM_COL32(210, 215, 225, 255), 10);

    if (hovered) ImGui::SetTooltip("Drag platter to scratch / scrub");
    return scrubSec;
}

void LedMeter(float level, float width, float height, int leds) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    float db = level > 1e-5f ? 20.0f * std::log10(level) : -60.0f;
    float norm = std::clamp((db + 42.0f) / 42.0f, 0.0f, 1.0f);
    int lit = int(std::round(norm * leds));

    float stepY = height / float(leds);
    float r = std::min(width * 0.42f, stepY * 0.34f);
    float cx = p0.x + width * 0.5f;

    for (int i = 0; i < leds; ++i) {
        float cy = p0.y + height - (i + 0.5f) * stepY;
        ImU32 col = IM_COL32(34, 37, 43, 255);
        if (i < lit) {
            if (i >= leds - 2)      col = IM_COL32(255, 50, 60, 255);
            else if (i >= leds - 4) col = IM_COL32(255, 195, 35, 255);
            else                    col = IM_COL32(30, 220, 120, 255);
        }
        dl->AddCircleFilled(ImVec2(cx, cy), r, col, 12);
        dl->AddCircle(ImVec2(cx, cy), r, IM_COL32(15, 16, 20, 180), 12, 1.0f);
    }
    ImGui::Dummy(ImVec2(width, height));
}

bool HardwareButton(const char* id, const char* label, ImVec2 size, bool active,
                    ImU32 activeBg, ImU32 activeText, ImU32 idleBg) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + size.x, p0.y + size.y);
    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 bg = active ? activeBg : idleBg;
    if (hovered && !active) bg = IM_COL32(55, 59, 68, 255);
    if (held) bg = active ? activeBg : IM_COL32(66, 72, 84, 255);

    dl->AddRectFilled(p0, p1, bg, 4.0f);
    dl->AddRect(p0, p1, active ? IM_COL32(255, 255, 255, 110) : IM_COL32(68, 72, 82, 220), 4.0f, 0, 1.0f);

    // Subtle top bevel highlight
    dl->AddLine(ImVec2(p0.x + 2, p0.y + 1), ImVec2(p1.x - 2, p0.y + 1), IM_COL32(255, 255, 255, 25));

    ImVec2 ts = ImGui::CalcTextSize(label);
    ImVec2 tp((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f);
    dl->AddText(tp, active ? activeText : IM_COL32(215, 220, 230, 255), label);
    return pressed;
}

void RenderVideoTransition(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                           ImTextureID texA, ImTextureID texB, float xf, int transitionIdx) {
    dl->AddRectFilled(p0, p1, IM_COL32(8, 9, 12, 255), 2.0f);
    if (!texA && !texB) {
        ImVec2 ts = ImGui::CalcTextSize("Load an MP4 video on Deck A or B");
        dl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f),
                    IM_COL32(120, 128, 142, 220), "Load an MP4 video on Deck A or B");
        return;
    }
    xf = std::clamp(xf, 0.0f, 1.0f);
    if (texA && !texB) { dl->AddImage(texA, p0, p1); return; }
    if (!texA && texB) { dl->AddImage(texB, p0, p1); return; }

    const float w = p1.x - p0.x, h = p1.y - p0.y;
    const float cx = (p0.x + p1.x) * 0.5f, cy = (p0.y + p1.y) * 0.5f;
    dl->PushClipRect(p0, p1, true);

    switch (transitionIdx) {
    case 1: // Cut
        dl->AddImage(xf < 0.5f ? texA : texB, p0, p1);
        break;
    case 2: { // Wipe (horizontal)
        float sx = p0.x + w * (1.0f - xf);
        dl->AddImage(texA, p0, ImVec2(sx, p1.y), ImVec2(0, 0), ImVec2(1.0f - xf, 1));
        dl->AddImage(texB, ImVec2(sx, p0.y), p1, ImVec2(1.0f - xf, 0), ImVec2(1, 1));
        break;
    }
    case 3: { // Slide (horizontal push)
        float dx = w * xf;
        dl->AddImage(texA, ImVec2(p0.x - dx, p0.y), ImVec2(p1.x - dx, p1.y));
        dl->AddImage(texB, ImVec2(p0.x + w - dx, p0.y), ImVec2(p1.x + w - dx, p1.y));
        break;
    }
    case 4: { // Vertical Slide
        float dy = h * xf;
        dl->AddImage(texA, ImVec2(p0.x, p0.y - dy), ImVec2(p1.x, p1.y - dy));
        dl->AddImage(texB, ImVec2(p0.x, p0.y + h - dy), ImVec2(p1.x, p1.y + h - dy));
        break;
    }
    case 5: { // Doors (split A open from center revealing B)
        dl->AddImage(texB, p0, p1);
        float halfW = w * 0.5f * (1.0f - xf);
        if (halfW > 1.0f) {
            dl->AddImage(texA, p0, ImVec2(p0.x + halfW, p1.y), ImVec2(0, 0), ImVec2(0.5f * (1.0f - xf), 1));
            dl->AddImage(texA, ImVec2(p1.x - halfW, p0.y), p1, ImVec2(1.0f - 0.5f * (1.0f - xf), 0), ImVec2(1, 1));
        }
        break;
    }
    case 6: { // Zoom
        dl->AddImage(texA, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * (1.0f - xf))));
        float s = 0.25f + 0.75f * xf;
        ImVec2 q0(cx - w * 0.5f * s, cy - h * 0.5f * s);
        ImVec2 q1(cx + w * 0.5f * s, cy + h * 0.5f * s);
        dl->AddImage(texB, q0, q1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * xf)));
        break;
    }
    case 7: { // Satellite (orbiting scaling sweep)
        dl->AddImage(texA, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * (1.0f - xf * 0.85f))));
        float ang = (1.0f - xf) * 3.14159265f * 1.5f;
        float orbit = (1.0f - xf) * w * 0.28f;
        float s = 0.22f + 0.78f * xf;
        float bx = cx + std::cos(ang) * orbit;
        float by = cy + std::sin(ang) * orbit * 0.55f;
        ImVec2 q0(bx - w * 0.5f * s, by - h * 0.5f * s);
        ImVec2 q1(bx + w * 0.5f * s, by + h * 0.5f * s);
        dl->AddImage(texB, q0, q1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, xf * 1.4f))));
        break;
    }
    case 8: { // Blinds (6 vertical slats)
        dl->AddImage(texA, p0, p1);
        constexpr int slats = 6;
        float sw = w / slats;
        for (int i = 0; i < slats; ++i) {
            float x0 = p0.x + i * sw;
            float bw = sw * xf;
            if (bw > 0.5f) {
                float u0 = float(i) / slats, u1 = (float(i) + xf) / slats;
                dl->AddImage(texB, ImVec2(x0, p0.y), ImVec2(x0 + bw, p1.y), ImVec2(u0, 0), ImVec2(u1, 1));
            }
        }
        break;
    }
    case 9: // Additive
        dl->AddImage(texA, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, (1.0f - xf) * 1.5f))));
        dl->AddImage(texB, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, xf * 1.5f))));
        break;
    default: // 0: Fade
        dl->AddImage(texA, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
        dl->AddImage(texB, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * xf)));
        break;
    }
    dl->PopClipRect();
}

} // namespace fdj::ui
