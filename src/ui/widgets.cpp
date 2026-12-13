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

    // Metallic brushed silver/gunmetal bevel outer ring (exact Freedom DJ Pro platter look)
    dl->AddCircleFilled(ImVec2(center.x, center.y + 3.0f), radius + 1.5f, IM_COL32(6, 7, 9, 225), 64);
    dl->AddCircleFilled(center, radius, IM_COL32(72, 76, 84, 255), 64);
    dl->AddCircle(center, radius, active ? accentCol : IM_COL32(138, 144, 156, 230), 64, active ? 2.2f : 1.5f);
    dl->AddCircleFilled(center, radius * 0.94f, IM_COL32(34, 37, 42, 255), 64);
    dl->AddCircle(center, radius * 0.94f, IM_COL32(115, 122, 134, 180), 64, 1.0f);

    // Subtle stroboscope tick ring
    const int dots = 60;
    float dotR = radius * 0.90f;
    for (int i = 0; i < dots; ++i) {
        float a = float(angleRad) + (float(i) / dots) * 2.0f * kPi;
        ImVec2 dp(center.x + std::cos(a) * dotR, center.y + std::sin(a) * dotR);
        bool major = (i % 5 == 0);
        dl->AddCircleFilled(dp, major ? 1.5f : 0.9f,
                            major ? IM_COL32(195, 202, 214, 200) : IM_COL32(110, 116, 128, 140), 6);
    }

    // Glossy black vinyl platter with concentric grooves
    float vinylR = radius * 0.85f;
    float labelR = radius * 0.48f;
    dl->AddCircleFilled(center, vinylR, IM_COL32(16, 18, 22, 255), 64);
    for (int g = 1; g <= 7; ++g) {
        float gr = labelR + (vinylR - labelR) * (float(g) / 8.0f);
        dl->AddCircle(center, gr, IM_COL32(34, 38, 46, 185), 56, 1.0f);
    }

    // Glowing accent playback ring around center LCD / video disc
    dl->AddCircle(center, labelR + 3.0f, playing ? accentCol : IM_COL32(68, 74, 86, 220), 48, playing ? 2.6f : 1.5f);

    // Spinning vinyl position marker line
    float a = float(angleRad);
    float ca = std::cos(a), sa = std::sin(a);
    dl->AddLine(ImVec2(center.x + ca * (labelR + 5.0f), center.y + sa * (labelR + 5.0f)),
                ImVec2(center.x + ca * (vinylR - 4.0f), center.y + sa * (vinylR - 4.0f)),
                IM_COL32(235, 242, 255, 230), 2.5f);

    // Center circular LCD / Live Video Disc (just like Freedom DJ Pro mockup!)
    if (videoTex) {
        ImVec2 vp0(center.x - labelR, center.y - labelR);
        ImVec2 vp1(center.x + labelR, center.y + labelR);
        dl->AddImageRounded(videoTex, vp0, vp1, ImVec2(0.18f, 0.0f), ImVec2(0.82f, 1.0f),
                            IM_COL32(255, 255, 255, 255), labelR);
        dl->AddCircle(center, labelR, IM_COL32(20, 22, 26, 220), 48, 1.5f);
        if (bpm > 0.0) {
            char bbuf[24];
            std::snprintf(bbuf, sizeof(bbuf), "%.2f", bpm);
            ImVec2 ts = ImGui::CalcTextSize(bbuf);
            dl->AddRectFilled(ImVec2(center.x - ts.x * 0.5f - 4, center.y + labelR * 0.25f - 2),
                              ImVec2(center.x + ts.x * 0.5f + 4, center.y + labelR * 0.25f + ts.y + 2),
                              IM_COL32(10, 12, 16, 185), 3.0f);
            dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y + labelR * 0.25f), IM_COL32(240, 245, 255, 255), bbuf);
        }
    } else {
        dl->AddCircleFilled(center, labelR, IM_COL32(24, 28, 34, 255), 48);
        dl->AddCircle(center, labelR, IM_COL32(76, 82, 94, 220), 48, 1.2f);
        dl->AddCircleFilled(center, 3.0f, IM_COL32(160, 168, 180, 255), 12);
        if (centerLabel && centerLabel[0]) {
            ImVec2 ts = ImGui::CalcTextSize(centerLabel);
            dl->AddText(ImVec2(center.x - ts.x * 0.5f, center.y - ts.y - 5.0f),
                        IM_COL32(220, 228, 240, 235), centerLabel);
        }
        if (bpm > 0.0) {
            char bbuf[24];
            std::snprintf(bbuf, sizeof(bbuf), "%.2f", bpm);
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

bool LedPad(const char* id, const char* label, ImVec2 size, bool active, ImU32 ledCol) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImVec2 p1(p0.x + size.x, p0.y + size.y);
    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();
    bool held = ImGui::IsItemActive();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImU32 bg = held ? IM_COL32(60, 65, 75, 255) : (hovered ? IM_COL32(48, 52, 60, 255) : IM_COL32(36, 39, 45, 255));
    dl->AddRectFilled(p0, p1, bg, 4.0f);
    dl->AddRect(p0, p1, active ? ledCol : IM_COL32(64, 68, 78, 220), 4.0f, 0, active ? 1.5f : 1.0f);

    // Top-left glowing square LED indicator (exact Freedom DJ Pro mockup!)
    ImVec2 l0(p0.x + 6.0f, p0.y + 5.0f), l1(p0.x + 12.0f, p0.y + 11.0f);
    dl->AddRectFilled(l0, l1, active ? ledCol : IM_COL32(75, 82, 95, 190), 1.5f);
    if (active) dl->AddRect(ImVec2(l0.x - 1, l0.y - 1), ImVec2(l1.x + 1, l1.y + 1), ledCol, 2.0f);

    ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2((p0.x + p1.x - ts.x) * 0.5f, p1.y - ts.y - 6.0f),
                active ? IM_COL32(245, 248, 255, 255) : IM_COL32(190, 196, 208, 255), label);
    return pressed;
}

void SegmentedVuBar(float level, float width, float height, int segments) {
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), IM_COL32(14, 16, 20, 255), 2.0f);

    float db = level > 1e-5f ? 20.0f * std::log10(level) : -60.0f;
    float norm = std::clamp((db + 42.0f) / 42.0f, 0.0f, 1.0f);
    int lit = int(std::round(norm * segments));

    float segH = (height - 4.0f) / float(segments);
    for (int i = 0; i < segments; ++i) {
        float y1 = p0.y + height - 2.0f - i * segH;
        float y0 = y1 - segH + 1.5f;
        ImU32 col = IM_COL32(30, 34, 42, 255);
        if (i < lit) {
            float frac = float(i) / float(segments);
            if (frac >= 0.85f)      col = IM_COL32(255, 55, 65, 255);   // red peak
            else if (frac >= 0.68f) col = IM_COL32(255, 205, 40, 255);  // amber
            else if (frac >= 0.35f) col = IM_COL32(35, 225, 130, 255);  // green
            else                    col = IM_COL32(25, 185, 235, 255);  // cyan base
        }
        dl->AddRectFilled(ImVec2(p0.x + 2, y0), ImVec2(p0.x + width - 2, y1), col, 1.0f);
    }
    ImGui::Dummy(ImVec2(width, height));
}

void RenderVideoTransition(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                           ImTextureID texA, ImTextureID texB, float xf, int transitionIdx,
                           float audioPeak, float timeSec, int visualMode, int videoFx) {
    dl->AddRectFilled(p0, p1, IM_COL32(8, 9, 12, 255), 2.0f);
    const float w = p1.x - p0.x, h = p1.y - p0.y;
    const float cx = (p0.x + p1.x) * 0.5f, cy = (p0.y + p1.y) * 0.5f;

    if (!texA && !texB) {
        // Built-in live Audio Visualizer (manual: "displays visualizations when there is no video available")
        dl->PushClipRect(p0, p1, true);
        float energy = std::clamp(audioPeak * 1.4f, 0.05f, 1.0f);
        if (visualMode == 0) { // Neon Spectrum Bars
            constexpr int bars = 24;
            float bw = w / bars;
            for (int i = 0; i < bars; ++i) {
                float wave = 0.5f + 0.5f * std::sin(timeSec * 4.5f + i * 0.55f) * std::cos(timeSec * 2.1f - i * 0.3f);
                float bh = std::max(4.0f, h * 0.85f * energy * wave);
                float x0 = p0.x + i * bw + 1.0f, x1 = x0 + bw - 2.0f;
                ImU32 col = IM_COL32(int(30 + 210 * float(i) / bars), int(190 - 110 * float(i) / bars), 240, 230);
                dl->AddRectFilled(ImVec2(x0, p1.y - bh), ImVec2(x1, p1.y), col, 2.0f);
            }
        } else if (visualMode == 1) { // Neon Tunnel
            for (int r = 1; r <= 10; ++r) {
                float phase = std::fmod(timeSec * 1.2f + r * 0.1f, 1.0f);
                float rad = phase * std::max(w, h) * 0.65f * (0.85f + 0.35f * energy);
                ImU32 col = IM_COL32(int(20 + 220 * phase), int(180 * (1.0f - phase)), 255, int(220 * (1.0f - phase * 0.6f)));
                dl->AddCircle(ImVec2(cx, cy), rad, col, 32, 2.0f);
            }
        } else { // Pulse Rings + Horizon
            dl->AddCircleFilled(ImVec2(cx, cy), std::min(w, h) * (0.14f + 0.28f * energy), IM_COL32(22, 165, 224, 90), 40);
            dl->AddCircle(ImVec2(cx, cy), std::min(w, h) * (0.18f + 0.32f * energy), IM_COL32(245, 72, 88, 220), 40, 2.5f);
            for (int i = 0; i < 6; ++i) {
                float y = cy + (i + 1) * (h * 0.08f);
                dl->AddLine(ImVec2(p0.x, y), ImVec2(p1.x, y), IM_COL32(22, 165, 224, 120));
            }
        }
        dl->PopClipRect();
        return;
    }

    // Video FX: Zoom Pulse (scales p0..p1 slightly on beat energy)
    ImVec2 dp0 = p0, dp1 = p1;
    if (videoFx == 2) {
        float zoom = 1.0f + std::clamp(audioPeak * 0.14f, 0.0f, 0.14f);
        dp0 = ImVec2(cx - w * 0.5f * zoom, cy - h * 0.5f * zoom);
        dp1 = ImVec2(cx + w * 0.5f * zoom, cy + h * 0.5f * zoom);
    }

    xf = std::clamp(xf, 0.0f, 1.0f);
    dl->PushClipRect(p0, p1, true);
    if (texA && !texB) { dl->AddImage(texA, dp0, dp1); }
    else if (!texA && texB) { dl->AddImage(texB, dp0, dp1); }
    else {
        const float dw = dp1.x - dp0.x, dh = dp1.y - dp0.y;
        switch (transitionIdx) {
        case 1: dl->AddImage(xf < 0.5f ? texA : texB, dp0, dp1); break;
        case 2: {
            float sx = dp0.x + dw * (1.0f - xf);
            dl->AddImage(texA, dp0, ImVec2(sx, dp1.y), ImVec2(0, 0), ImVec2(1.0f - xf, 1));
            dl->AddImage(texB, ImVec2(sx, dp0.y), dp1, ImVec2(1.0f - xf, 0), ImVec2(1, 1));
            break;
        }
        case 3: {
            float dx = dw * xf;
            dl->AddImage(texA, ImVec2(dp0.x - dx, dp0.y), ImVec2(dp1.x - dx, dp1.y));
            dl->AddImage(texB, ImVec2(dp0.x + dw - dx, dp0.y), ImVec2(dp1.x + dw - dx, dp1.y));
            break;
        }
        case 4: {
            float dy = dh * xf;
            dl->AddImage(texA, ImVec2(dp0.x, dp0.y - dy), ImVec2(dp1.x, dp1.y - dy));
            dl->AddImage(texB, ImVec2(dp0.x, dp0.y + dh - dy), ImVec2(dp1.x, dp1.y + dh - dy));
            break;
        }
        case 5: {
            dl->AddImage(texB, dp0, dp1);
            float halfW = dw * 0.5f * (1.0f - xf);
            if (halfW > 1.0f) {
                dl->AddImage(texA, dp0, ImVec2(dp0.x + halfW, dp1.y), ImVec2(0, 0), ImVec2(0.5f * (1.0f - xf), 1));
                dl->AddImage(texA, ImVec2(dp1.x - halfW, dp0.y), dp1, ImVec2(1.0f - 0.5f * (1.0f - xf), 0), ImVec2(1, 1));
            }
            break;
        }
        case 6: {
            dl->AddImage(texA, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * (1.0f - xf))));
            float s = 0.25f + 0.75f * xf;
            dl->AddImage(texB, ImVec2(cx - dw * 0.5f * s, cy - dh * 0.5f * s), ImVec2(cx + dw * 0.5f * s, cy + dh * 0.5f * s),
                         ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * xf)));
            break;
        }
        case 7: {
            dl->AddImage(texA, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * (1.0f - xf * 0.85f))));
            float ang = (1.0f - xf) * 3.14159265f * 1.5f;
            float orbit = (1.0f - xf) * dw * 0.28f;
            float s = 0.22f + 0.78f * xf;
            float bx = cx + std::cos(ang) * orbit, by = cy + std::sin(ang) * orbit * 0.55f;
            dl->AddImage(texB, ImVec2(bx - dw * 0.5f * s, by - dh * 0.5f * s), ImVec2(bx + dw * 0.5f * s, by + dh * 0.5f * s),
                         ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, xf * 1.4f))));
            break;
        }
        case 8: {
            dl->AddImage(texA, dp0, dp1);
            constexpr int slats = 6;
            float sw = dw / slats;
            for (int i = 0; i < slats; ++i) {
                float x0 = dp0.x + i * sw, bw = sw * xf;
                if (bw > 0.5f) dl->AddImage(texB, ImVec2(x0, dp0.y), ImVec2(x0 + bw, dp1.y), ImVec2(float(i) / slats, 0), ImVec2((float(i) + xf) / slats, 1));
            }
            break;
        }
        case 9:
            dl->AddImage(texA, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, (1.0f - xf) * 1.5f))));
            dl->AddImage(texB, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * std::min(1.0f, xf * 1.5f))));
            break;
        default:
            dl->AddImage(texA, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 255));
            dl->AddImage(texB, dp0, dp1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, int(255 * xf)));
            break;
        }
    }

    // Post-Video FX overlays
    if (videoFx == 1 && std::fmod(timeSec * 12.0f, 1.0f) < 0.35f) {
        dl->AddRectFilled(p0, p1, IM_COL32(255, 255, 255, 110)); // Strobe flash
    } else if (videoFx == 3) {
        float barH = h * 0.12f;
        dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + barH), IM_COL32(0, 0, 0, 255));
        dl->AddRectFilled(ImVec2(p0.x, p1.y - barH), p1, IM_COL32(0, 0, 0, 255)); // Cinema bars
    } else if (videoFx == 4) {
        dl->AddRectFilled(p0, p1, IM_COL32(22, 165, 224, 55)); // Neon Tint
    }
    dl->PopClipRect();
}

} // namespace fdj::ui
