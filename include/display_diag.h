#pragma once

// Diagnostics page primitives. Pure framebuffer drawing (no I2C, waits or heap),
// shared by the firmware and the native raster test.
//
//   y 0-11   inverted title bar: page title left, "n/15" right
//   y 14-52  body: three 13-pixel rows (or four 10-pixel rows for lists);
//            regular label left, bold value right-aligned
//   y 54-63  footer: "<B1 B2>" navigation, optional "B3 [icon]", "B4 [home]";
//            holding B4 turns it into a progress bar labelled "HOLD TO EXIT".

#include "display_home.h"

namespace DisplayDiag {
using DisplayHome::margin;
using DisplayHome::width;
constexpr int headerHeight = 12, bodyTop = 14, bodyHeight = 39;
constexpr int footerTop = 54, footerBaseline = 63;
constexpr int right = width - margin;  // Exclusive right edge of the content area (x=123 is last).

inline int rowHeight(int rows) { return rows >= 4 ? 10 : 13; }
inline int rowTop(int row, int rows = 3) { return bodyTop + row * rowHeight(rows); }
inline int rowBaseline(int row, int rows = 3) { return rowTop(row, rows) + (rows >= 4 ? 8 : 10); }

// Exact ink width (side bearings included) for alignment.
inline int inkWidth(u8g2_t* oled, const char* text, int* left = nullptr) {
  const DisplayHome::TextMetrics m = DisplayHome::measure(oled, text);
  if (left) *left = m.left;
  return m.width;
}

// Draw `text` right-aligned so its last ink column is rightEdge-1.
inline void drawRight(u8g2_t* oled, int rightEdge, int baseline, const char* text) {
  int left = 0;
  const int w = inkWidth(oled, text, &left);
  if (w) u8g2_DrawStr(oled, rightEdge - w - left, baseline, text);
}
inline void drawLeft(u8g2_t* oled, int x, int baseline, const char* text) {
  int left = 0;
  if (inkWidth(oled, text, &left)) u8g2_DrawStr(oled, x - left, baseline, text);
}

// Choose the first font in which `text` fits `maxWidth` (bold, then regular,
// then 5x7); otherwise truncate in 5x7 and mark it with "..".
inline void fit(u8g2_t* oled, const char* text, int maxWidth, char (&out)[40],
                const uint8_t* preferred = u8g2_font_helvB08_tr) {
  const uint8_t* fonts[] = {preferred, u8g2_font_helvR08_tr, u8g2_font_5x7_tr};
  snprintf(out, sizeof(out), "%s", text);
  for (const uint8_t* font : fonts) {
    u8g2_SetFont(oled, font);
    if (inkWidth(oled, out) <= maxWidth) return;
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
  u8g2_SetFont(oled, u8g2_font_helvR08_tr);
  const int counterWidth = inkWidth(oled, counter);
  drawRight(oled, right, 10, counter);
  char shown[40];
  fit(oled, title, right - margin - counterWidth - 6, shown);
  drawLeft(oled, margin, 10, shown);
  u8g2_SetDrawColor(oled, 1);
}

// Regular label at the left, bold value right-aligned (shrinks/truncates to fit).
inline void drawRow(u8g2_t* oled, int row, const char* label, const char* value, int rows = 3) {
  const int baseline = rowBaseline(row, rows);
  u8g2_SetFont(oled, u8g2_font_helvR08_tr);
  const int labelWidth = *label ? inkWidth(oled, label) : 0;
  if (labelWidth) drawLeft(oled, margin, baseline, label);
  char shown[40];
  fit(oled, value, right - margin - labelWidth - (labelWidth ? 6 : 0), shown);
  drawRight(oled, right, baseline, shown);
}

enum class Mark { None, Ok, Fail };
// 7x7 tick / cross, or a short dash for "not attempted".
inline void drawMark(u8g2_t* oled, int x, int baseline, Mark mark) {
  const int top = baseline - 7;
  if (mark == Mark::Ok) {
    u8g2_DrawLine(oled, x, top + 4, x + 2, top + 6);
    u8g2_DrawLine(oled, x, top + 3, x + 2, top + 5);
    u8g2_DrawLine(oled, x + 2, top + 6, x + 6, top + 1);
    u8g2_DrawLine(oled, x + 2, top + 5, x + 6, top);
  } else if (mark == Mark::Fail) {
    u8g2_DrawLine(oled, x, top, x + 6, top + 6);
    u8g2_DrawLine(oled, x + 6, top, x, top + 6);
    u8g2_DrawLine(oled, x + 1, top, x + 6, top + 5);
    u8g2_DrawLine(oled, x + 5, top, x, top + 5);
  } else {
    u8g2_DrawBox(oled, x + 1, top + 3, 5, 2);
  }
}

// List entry: regular index at the left, bold text after it, and on the right
// either a bold status word or (with `mark`) a tick/cross/dash.
inline void drawEntry(u8g2_t* oled, int row, int rows, const char* index, const char* text,
                      const char* status, const Mark* mark = nullptr) {
  const int baseline = rowBaseline(row, rows);
  int x = margin;
  if (*index) {
    u8g2_SetFont(oled, u8g2_font_helvR08_tr);
    drawLeft(oled, x, baseline, index);
    x += inkWidth(oled, index) + 5;
  }
  int statusWidth = 0;
  if (mark) {
    statusWidth = 7;
    drawMark(oled, right - 7, baseline, *mark);
  } else if (*status) {
    u8g2_SetFont(oled, u8g2_font_helvB08_tr);
    statusWidth = inkWidth(oled, status);
    drawRight(oled, right, baseline, status);
  }
  char shown[40];
  fit(oled, text, right - x - statusWidth - (statusWidth ? 6 : 0), shown);
  drawLeft(oled, x, baseline, shown);
}

// Centred message inside the body (e.g. "Invalid config").
inline void drawMessage(u8g2_t* oled, int row, const char* text,
                        const uint8_t* font = u8g2_font_helvB10_tr) {
  char shown[40];
  fit(oled, text, right - margin, shown, font);
  DisplayHome::centeredLine(oled, shown, rowTop(row), rowHeight(3));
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

// B3 action icons: 7x7 pixel art, one string per row ('#' = lit).
enum class Action { None, Renew, Pair, Next };
inline void drawPixels(u8g2_t* oled, int x, int top, const char* const (&rows)[7]) {
  for (int y = 0; y < 7; ++y)
    for (int i = 0; rows[y][i]; ++i)
      if (rows[y][i] == '#') u8g2_DrawPixel(oled, x + i, top + y);
}
inline void drawAction(u8g2_t* oled, int x, int top, Action action) {
  static const char* const renew[7] = {  // Refresh arrow.
      "..###.#", ".#...##", "#...###", "#......", "#.....#", ".#...#.", "..###.."};
  static const char* const pair[7] = {   // Bluetooth rune.
      "...#...", "...##..", ".#.#.#.", "..###..", ".#.#.#.", "...##..", "...#..."};
  static const char* const next[7] = {   // Skip forward.
      "#....##", "##...##", "###..##", "####.##", "###..##", "##...##", "#....##"};
  if (action == Action::Renew) drawPixels(oled, x, top, renew);
  else if (action == Action::Pair) drawPixels(oled, x, top, pair);
  else if (action == Action::Next) drawPixels(oled, x, top, next);
}

// Footer: "<B1 B2>" at the left, "B3 [icon]" centred when B3 has an action,
// "B4 [home]" at the right. While B4 is held the footer becomes a progress bar
// (holdWidth 0..128) with "HOLD TO EXIT" centred inside it (XOR fill).
inline void drawFooter(u8g2_t* oled, Action action, bool releasePrompt, unsigned holdWidth) {
  u8g2_SetFont(oled, u8g2_font_helvB08_tr);
  u8g2_SetDrawColor(oled, 1);
  const int barHeight = DisplayHome::height - footerTop;
  const int baseline = footerBaseline - 1, top = baseline - 7;
  if (holdWidth) {
    DisplayHome::centeredLine(oled, "HOLD TO EXIT", footerTop, barHeight);
    u8g2_SetDrawColor(oled, 2);  // XOR keeps the label legible over the fill.
    u8g2_DrawBox(oled, 0, footerTop, holdWidth > unsigned(width) ? width : holdWidth, barHeight);
    u8g2_SetDrawColor(oled, 1);
    return;
  }
  if (releasePrompt) {
    DisplayHome::centeredLine(oled, "Release all buttons", footerTop, barHeight);
    return;
  }
  int x = margin;
  drawArrow(oled, x, top, -1);
  x += 6;
  drawLeft(oled, x, baseline, "B1");
  x += inkWidth(oled, "B1") + 4;
  drawLeft(oled, x, baseline, "B2");
  x += inkWidth(oled, "B2") + 2;
  drawArrow(oled, x, top, 1);
  const int groupEnd = x + 4;

  drawHome(oled, right - 7, top);
  drawRight(oled, right - 10, baseline, "B4");
  const int b4Start = right - 10 - inkWidth(oled, "B4");

  if (action != Action::None) {
    const int w = inkWidth(oled, "B3") + 3 + 7;
    const int start = groupEnd + (b4Start - groupEnd - w) / 2;
    drawLeft(oled, start, baseline, "B3");
    drawAction(oled, start + w - 7, top, action);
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

// Large pairing PIN below the status row, with a "PIN" caption.
inline void drawPin(u8g2_t* oled, unsigned long pin) {
  char digits[8];
  snprintf(digits, sizeof(digits), "%06lu", pin % 1000000UL);
  const int baseline = bodyTop + bodyHeight - 2;  // Digits occupy y=35..50.
  u8g2_SetFont(oled, u8g2_font_helvR08_tr);
  drawLeft(oled, margin, baseline - 4, "PIN");
  u8g2_SetFont(oled, u8g2_font_logisoso16_tn);
  int left = 0;
  const int w = inkWidth(oled, digits, &left);
  const int x = margin + 22 + (right - margin - 22 - w) / 2;
  u8g2_DrawStr(oled, x - left, baseline, digits);
}
}  // namespace DisplayDiag
