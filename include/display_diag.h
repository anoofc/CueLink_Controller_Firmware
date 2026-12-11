#pragma once

// Diagnostics page primitives. Pure framebuffer drawing (no I2C, waits or heap),
// shared by the firmware and the native raster test.
//
//   y 0-11   inverted title bar: page title left, "n/15" right
//   y 14-53  four 10-pixel rows: small label left, value right-aligned
//   y 55-63  footer: "<B1 B2>" navigation, optional B3 hint, "B4 [home]";
//            holding B4 fills the footer from the left (XOR) as exit progress.

#include "display_home.h"

namespace DisplayDiag {
using DisplayHome::margin;
using DisplayHome::width;
constexpr int headerHeight = 12, bodyTop = 14, rowHeight = 10, rowCount = 4;
constexpr int footerTop = 55, footerBaseline = 63;
constexpr int right = width - margin;  // Exclusive right edge of the content area (x=123 is last).

inline int rowTop(int row) { return bodyTop + row * rowHeight; }
inline int rowBaseline(int row) { return rowTop(row) + 8; }

// Exact ink width (side bearings included) for alignment.
inline int inkWidth(u8g2_t* oled, const char* text, int* left = nullptr) {
  const DisplayHome::TextMetrics m = DisplayHome::measure(oled, text);
  if (left) *left = m.left;
  return m.width;
}

// Draw `text` right-aligned so its last ink column is right-1.
inline void drawRight(u8g2_t* oled, int rightEdge, int baseline, const char* text) {
  int left = 0;
  const int w = inkWidth(oled, text, &left);
  if (w) u8g2_DrawStr(oled, rightEdge - w - left, baseline, text);
}

// Choose the largest font in which `text` fits `maxWidth`; otherwise truncate in
// the smallest font and mark it with "..". Writes the shown text to `out`.
inline void fit(u8g2_t* oled, const char* text, int maxWidth, char (&out)[40],
                const uint8_t* preferred = u8g2_font_6x10_tr) {
  const uint8_t* fonts[] = {preferred, u8g2_font_5x7_tr, u8g2_font_4x6_tr};
  snprintf(out, sizeof(out), "%s", text);
  for (const uint8_t* font : fonts) {
    u8g2_SetFont(oled, font);
    if (inkWidth(oled, out) <= maxWidth) return;
    if (font == u8g2_font_4x6_tr) break;
  }
  size_t length = strlen(out);
  while (length > 2) {
    out[--length] = '\0';
    char marked[40];
    snprintf(marked, sizeof(marked), "%s..", out);
    if (inkWidth(oled, marked) <= maxWidth) {
      snprintf(out, sizeof(out), "%s", marked);
      return;
    }
  }
}

inline void begin(u8g2_t* oled) {
  u8g2_SetFontMode(oled, 1);
  u8g2_SetDrawColor(oled, 1);
}
inline void end(u8g2_t* oled) {
  u8g2_SetDrawColor(oled, 1);
  u8g2_SetFontMode(oled, 0);
}

inline void drawHeader(u8g2_t* oled, const char* title, unsigned page, unsigned pageCount) {
  u8g2_SetDrawColor(oled, 1);
  u8g2_DrawRBox(oled, 0, 0, width, headerHeight, 2);
  u8g2_SetDrawColor(oled, 0);
  char counter[8];
  snprintf(counter, sizeof(counter), "%u/%u", page, pageCount);
  u8g2_SetFont(oled, u8g2_font_5x7_tr);
  const int counterWidth = inkWidth(oled, counter);
  drawRight(oled, right, 10, counter);
  char shown[40];
  fit(oled, title, right - margin - counterWidth - 6, shown, u8g2_font_helvB08_tr);
  int left = 0;
  inkWidth(oled, shown, &left);
  u8g2_DrawStr(oled, margin - left, 10, shown);
  u8g2_SetDrawColor(oled, 1);
}

// Label in 5x7 at the left, value right-aligned in the largest font that fits.
inline void drawRow(u8g2_t* oled, int row, const char* label, const char* value) {
  const int baseline = rowBaseline(row);
  u8g2_SetFont(oled, u8g2_font_5x7_tr);
  int left = 0;
  const int labelWidth = *label ? inkWidth(oled, label, &left) : 0;
  if (labelWidth) u8g2_DrawStr(oled, margin - left, baseline, label);
  char shown[40];
  fit(oled, value, right - margin - labelWidth - (labelWidth ? 6 : 0), shown);
  drawRight(oled, right, baseline, shown);
}

// A short status code right-aligned, long text (e.g. IP:port) fitted to the left.
inline void drawEntry(u8g2_t* oled, int row, const char* index, const char* text, const char* code) {
  const int baseline = rowBaseline(row);
  u8g2_SetFont(oled, u8g2_font_5x7_tr);
  int x = margin;
  if (*index) {
    int left = 0;
    const int w = inkWidth(oled, index, &left);
    u8g2_DrawStr(oled, x - left, baseline, index);
    x += w + 4;
  }
  int codeWidth = 0;
  if (*code) {
    u8g2_SetFont(oled, u8g2_font_6x10_tr);
    codeWidth = inkWidth(oled, code);
    drawRight(oled, right, baseline, code);
  }
  char shown[40];
  fit(oled, text, right - x - codeWidth - (codeWidth ? 5 : 0), shown, u8g2_font_5x7_tr);
  int left = 0;
  inkWidth(oled, shown, &left);
  u8g2_DrawStr(oled, x - left, baseline, shown);
}

// Centred message lines inside the body (e.g. "Invalid config").
inline void drawMessage(u8g2_t* oled, int row, const char* text, const uint8_t* font = u8g2_font_6x10_tr) {
  char shown[40];
  fit(oled, text, right - margin, shown, font);
  DisplayHome::centeredLine(oled, shown, rowTop(row), rowHeight);
}

// Small filled triangle pointing left (dir<0) or right (dir>0), 4 px wide, 7 tall.
inline void drawArrow(u8g2_t* oled, int x, int top, int dir) {
  for (int i = 0; i < 4; ++i) {
    const int column = dir < 0 ? x + i : x + 3 - i;
    u8g2_DrawVLine(oled, column, top + 3 - i, 1 + 2 * i);
  }
}

// Small house (7x7): B4 hold returns to the home screen.
inline void drawHome(u8g2_t* oled, int x, int top) {
  for (int i = 0; i < 4; ++i) u8g2_DrawHLine(oled, x + 3 - i, top + i, 1 + 2 * i);
  u8g2_DrawBox(oled, x + 1, top + 4, 5, 3);
  u8g2_SetDrawColor(oled, 0);
  u8g2_DrawVLine(oled, x + 3, top + 5, 2);
  u8g2_SetDrawColor(oled, 1);
}

// Footer: "<B1 B2>" grouped at the left, "B4 [home]" at the right, an optional
// B3 hint centred between them. holdWidth (0..128) fills the band (XOR).
inline void drawFooter(u8g2_t* oled, const char* hint, bool releasePrompt, unsigned holdWidth) {
  u8g2_SetFont(oled, u8g2_font_5x7_tr);
  u8g2_SetDrawColor(oled, 1);
  const int top = footerTop + 1, baseline = footerBaseline - 1;
  if (releasePrompt) {
    DisplayHome::centeredLine(oled, "Release all buttons", top, 7);
  } else {
    int left = 0, x = margin;
    drawArrow(oled, x, top, -1);
    x += 6;
    int w = inkWidth(oled, "B1", &left);
    u8g2_DrawStr(oled, x - left, baseline, "B1");
    x += w + 4;
    w = inkWidth(oled, "B2", &left);
    u8g2_DrawStr(oled, x - left, baseline, "B2");
    x += w + 2;
    drawArrow(oled, x, top, 1);
    const int groupEnd = x + 4;

    drawHome(oled, right - 7, top);
    const int b4Width = inkWidth(oled, "B4");
    drawRight(oled, right - 10, baseline, "B4");
    const int b4Start = right - 10 - b4Width;

    if (hint && *hint) {
      const int space = b4Start - groupEnd - 8;
      char shown[40];
      fit(oled, hint, space, shown, u8g2_font_5x7_tr);
      w = inkWidth(oled, shown, &left);
      u8g2_DrawStr(oled, groupEnd + 4 + (space - w) / 2 - left, baseline, shown);
      u8g2_SetFont(oled, u8g2_font_5x7_tr);
    }
  }
  if (holdWidth) {
    u8g2_SetDrawColor(oled, 2);  // XOR keeps the footer legible over the fill.
    u8g2_DrawBox(oled, 0, footerTop - 1, holdWidth > unsigned(width) ? width : holdWidth,
                 DisplayHome::height - (footerTop - 1));
    u8g2_SetDrawColor(oled, 1);
  }
}

// Signal strength as four rising bars (left edge x, baseline y).
inline unsigned signalBars(long rssi) {
  return rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : rssi >= -85 ? 1 : 0;
}
inline void drawBars(u8g2_t* oled, int x, int baseline, unsigned bars) {
  for (unsigned i = 0; i < 4; ++i) {
    const int h = 2 + 2 * i, bx = x + i * 4;
    if (i < bars) u8g2_DrawBox(oled, bx, baseline - h, 3, h);
    else u8g2_DrawHLine(oled, bx, baseline - 1, 3);
  }
}

// Large pairing PIN occupying rows 1-2, with a small "PIN" caption.
inline void drawPin(u8g2_t* oled, unsigned long pin) {
  char digits[8];
  snprintf(digits, sizeof(digits), "%06lu", pin % 1000000UL);
  u8g2_SetFont(oled, u8g2_font_5x7_tr);
  u8g2_DrawStr(oled, margin, rowTop(1) + 13, "PIN");
  u8g2_SetFont(oled, u8g2_font_logisoso16_tn);
  int left = 0;
  const int w = inkWidth(oled, digits, &left);
  const int x = margin + 20 + (right - margin - 20 - w) / 2;
  u8g2_DrawStr(oled, x - left, rowTop(1) + 18, digits);
}
}  // namespace DisplayDiag
