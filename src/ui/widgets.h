// Freedom DJ - GPL-3.0-or-later
// Custom hardware-style DJ widgets (knobs, faders, jog wheels, LED meters, tactile buttons).
#pragma once
#include <imgui.h>

namespace fdj::ui {

// Matte hardware rotary knob with arc indicator. Drag vertically to change, right-click or double-click to reset.
bool RotaryKnob(const char* id, const char* label, float* value, float minV, float maxV,
                float defaultV, float radius, ImU32 accentCol, bool bipolar = false, bool killed = false);

// Vertical hardware fader (channel volume or pitch). Returns true when changed.
bool VerticalFader(const char* id, float* value, float minV, float maxV, float defaultV,
                   float width, float height, ImU32 trackCol, bool centerZero = false);

// Horizontal hardware crossfader with dual-color A/B track.
bool HorizontalCrossfader(const char* id, float* value, float width, float height,
                          ImU32 colA, ImU32 colB);

// Realistic hardware Jog Wheel / Vinyl Platter (with optional circular live video texture).
// angleRad: current platter rotation angle. Returns delta seconds if user scrubs/drags the platter.
float JogWheel(const char* id, float radius, double angleRad, bool playing, ImU32 accentCol,
               const char* centerLabel, double bpm, ImTextureID videoTex = 0);

// Render composited Deck A + Deck B video with a real-time DJ transition (xf in [0,1]).
// When neither deck has video, renders a live beat-reactive visualizer (visualMode: 0=Spectrum, 1=Neon Tunnel, 2=Pulse Rings).
// videoFx: 0=None, 1=Strobe, 2=Zoom Pulse, 3=Cinema Bars, 4=Tint Glow.
void RenderVideoTransition(ImDrawList* dl, ImVec2 p0, ImVec2 p1,
                           ImTextureID texA, ImTextureID texB, float xf, int transitionIdx,
                           float audioPeak = 0.0f, float timeSec = 0.0f, int visualMode = 0, int videoFx = 0);

// Vertical LED dot VU meter (like a hardware mixer).
void LedMeter(float level, float width, float height, int leds = 12);

// Hardware-style tactile button with optional lit accent bar / glow.
bool HardwareButton(const char* id, const char* label, ImVec2 size, bool active,
                    ImU32 activeBg, ImU32 activeText = IM_COL32(255, 255, 255, 255),
                    ImU32 idleBg = IM_COL32(42, 45, 50, 255));

// Performance Pad with glowing top-left LED indicator dot (matches Freedom DJ Pro mockup).
bool LedPad(const char* id, const char* label, ImVec2 size, bool active, ImU32 ledCol);

// Segmented gradient bar VU meter (cyan/green -> yellow -> red rectangular LED bars).
void SegmentedVuBar(float level, float width, float height, int segments = 14);

} // namespace fdj::ui
