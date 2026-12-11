#pragma once

#include <clib/u8g2.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace DisplayHome {
constexpr int width = 128, height = 64, margin = 4;
constexpr int buttonCount = 4, buttonGap = 4;
constexpr int buttonWidth = (width - 2 * margin - (buttonCount - 1) * buttonGap) / buttonCount;
// Inverted title bar (shared look with diagnostics), one connection line
// (IP when connected, otherwise the state), a feedback band that doubles as
// the B4 hold fill, then the button boxes.
constexpr int headerHeight = 12;
constexpr int statusTop = 14, statusHeight = 14;
constexpr int feedbackTop = 31, feedbackHeight = 10;
constexpr int buttonTop = 45, buttonHeight = 18;

struct TextMetrics {
  int left = 0, width = 0, ascent = 0, descent = 0;
  int height() const { return ascent - descent; }
};

// U8g2's font-wide descent includes glyphs absent from e.g. "AB". Measure ink
// in a bounded, memory-only two-tile buffer to center the actual string. No I2C,
// waits, heap allocation, or changes to the live framebuffer are involved.
inline TextMetrics measure(u8g2_t* oled, const char* text) {
  uint8_t pixels[width * 2] = {};
  u8g2_t probe = *oled;
  const uint8_t* font = oled->font;
  u8g2_SetupBuffer(&probe, pixels, 2, u8g2_ll_hvline_vertical_top_lsb, U8G2_R0);
  u8g2_SetFont(&probe, font);
  u8g2_SetFontMode(&probe, 1);
  const int baseline = u8g2_GetAscent(&probe);
  const int stringWidth = u8g2_GetStrWidth(&probe, text);
  u8g2_DrawStr(&probe, margin, baseline, text);
  int left = width, right = -1, top = 16, bottom = -1;
  const int scanWidth = stringWidth + 2 * margin < width ? stringWidth + 2 * margin : width;
  for (int y = 0; y < 16; ++y) {
    for (int x = 0; x < scanWidth; ++x) {
      if (!(pixels[(y / 8) * width + x] & (1U << (y % 8)))) continue;
      if (x < left) left = x;
      if (x > right) right = x;
      if (y < top) top = y;
      if (y > bottom) bottom = y;
    }
  }
  TextMetrics result;
  if (right >= left) {
    result.left = left - margin;
    result.width = right - left + 1;
    result.ascent = baseline - top;
    result.descent = baseline - bottom - 1;
  }
  return result;
}

inline int centeredBaseline(const TextMetrics& text, int top, int rowHeight) {
  return top + (rowHeight - text.height()) / 2 + text.ascent;
}

inline void centeredLine(u8g2_t* oled, const char* value, int top, int rowHeight) {
  const TextMetrics text = measure(oled, value);
  if (!text.width) return;
  u8g2_DrawStr(oled, (width - text.width) / 2 - text.left,
               centeredBaseline(text, top, rowHeight), value);
}

inline void drawHeader(u8g2_t* oled) {
  u8g2_SetDrawColor(oled, 1);
  u8g2_DrawRBox(oled, 0, 0, width, headerHeight, 2);
  u8g2_SetDrawColor(oled, 0);
  u8g2_SetFont(oled, u8g2_font_helvB08_tr);
  const TextMetrics brand = measure(oled, "CueLink"), mode = measure(oled, "RUN");
  u8g2_DrawStr(oled, margin - brand.left, 10, "CueLink");
  u8g2_DrawStr(oled, width - margin - mode.width - mode.left, 10, "RUN");
  u8g2_SetDrawColor(oled, 1);
}

// Largest bold font in which `text` fits; `out` receives the text shown,
// truncated with ".." only if even the smallest font is too wide.
inline void fitLine(u8g2_t* oled, const char* text, int maxWidth, char (&out)[32]) {
  const uint8_t* fonts[] = {u8g2_font_helvB10_tr, u8g2_font_helvB08_tr};
  snprintf(out, sizeof(out), "%s", text);
  for (const uint8_t* font : fonts) {
    u8g2_SetFont(oled, font);
    if (measure(oled, out).width <= maxWidth) return;
  }
  size_t length = strlen(out);
  while (length > 2) {
    out[--length] = '\0';
    char marked[32];
    snprintf(marked, sizeof(marked), "%s..", out);
    if (measure(oled, marked).width <= maxWidth) { snprintf(out, sizeof(out), "%s", marked); return; }
  }
}

// One line: the IP address when connected, otherwise the connection state.
inline void drawStatus(u8g2_t* oled, const char* line) {
  char shown[32];
  fitLine(oled, line, width - 2 * margin, shown);
  centeredLine(oled, shown, statusTop, statusHeight);
}

inline void abbreviate(const char* label, char (&out)[5]) {
  snprintf(out, sizeof(out), strlen(label) > 4 ? "%.3s." : "%s", label);
}

// Bold label font that fits a button box (falls back to 5x7 for wide labels).
inline void setLabelFont(u8g2_t* oled, const char* label, int boxHeight) {
  const uint8_t* fonts[] = {u8g2_font_helvB10_tr, u8g2_font_helvB08_tr, u8g2_font_5x7_tr};
  for (const uint8_t* font : fonts) {
    u8g2_SetFont(oled, font);
    const TextMetrics m = measure(oled, label);
    if (m.width <= buttonWidth - 6 && m.height() <= boxHeight - 6) return;
  }
}

inline void drawIndicator(u8g2_t* oled, unsigned index, const char* name, bool pressed,
                          int top, int boxHeight) {
  const int x = margin + index * (buttonWidth + buttonGap);
  if (pressed) u8g2_DrawRBox(oled, x, top, buttonWidth, boxHeight, 3);
  else u8g2_DrawRFrame(oled, x, top, buttonWidth, boxHeight, 3);
  char label[5];
  abbreviate(name, label);
  setLabelFont(oled, label, boxHeight);
  const TextMetrics text = measure(oled, label);
  u8g2_SetDrawColor(oled, pressed ? 0 : 1);
  if (text.width) u8g2_DrawStr(oled, x + (buttonWidth - text.width) / 2 - text.left,
                              centeredBaseline(text, top, boxHeight), label);
  u8g2_SetDrawColor(oled, 1);
}

// holdWidth (0..128) fills the feedback band left to right; XOR keeps its text legible.
inline void draw(u8g2_t* oled, const char* status,
                 const char* const (&labels)[buttonCount], uint8_t pressed,
                 const char* feedback, unsigned holdWidth) {
  drawHeader(oled);
  drawStatus(oled, status);
  // While B4 is held the band is a progress bar with its label centred inside.
  const char* band = feedback && *feedback ? feedback : "";
  if (holdWidth) {
    u8g2_SetFont(oled, u8g2_font_helvB08_tr);
    band = "DIAGNOSTICS";  // Longest label that fits whole; never truncated.
    const char* const labels[] = {"HOLD FOR DIAGNOSTICS", "HOLD: DIAGNOSTICS"};
    for (const char* label : labels)
      if (measure(oled, label).width <= width - 2 * margin - 4) { band = label; break; }
  }
  if (*band) {
    u8g2_SetFont(oled, u8g2_font_helvB08_tr);
    char line[32];
    snprintf(line, sizeof(line), "%s", band);
    while (strlen(line) && u8g2_GetStrWidth(oled, line) > width - 2 * margin)
      line[strlen(line) - 1] = '\0';
    u8g2_SetFontMode(oled, 1);
    centeredLine(oled, line, feedbackTop, feedbackHeight);
    u8g2_SetFontMode(oled, 0);
  }
  if (holdWidth) {
    u8g2_SetDrawColor(oled, 2);
    u8g2_DrawBox(oled, 0, feedbackTop, holdWidth > unsigned(width) ? width : holdWidth, feedbackHeight);
    u8g2_SetDrawColor(oled, 1);
  }
  for (unsigned i = 0; i < buttonCount; ++i)
    drawIndicator(oled, i, labels[i], pressed & (1U << i), buttonTop, buttonHeight);
}
}  // namespace DisplayHome
