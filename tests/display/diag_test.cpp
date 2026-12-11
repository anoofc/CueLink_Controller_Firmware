#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <initializer_list>
#include "display_diag.h"

// Native raster checks for the diagnostics page primitives with worst-case text.
struct Bounds {
  int left = 128, right = -1, top = 64, bottom = -1;
  bool empty() const { return right < 0; }
};
static Bounds bounds(const uint8_t* pixels, int x0, int y0, int x1, int y1) {
  Bounds b;
  for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) {
    if (!(pixels[(y / 8) * 128 + x] & (1U << (y % 8)))) continue;
    if (x < b.left) b.left = x;
    if (x > b.right) b.right = x;
    if (y < b.top) b.top = y;
    if (y > b.bottom) b.bottom = y;
  }
  return b;
}
static void capture(const uint8_t* pixels, const char* directory, const char* name) {
  if (!directory) return;
  char path[512]; snprintf(path, sizeof(path), "%s/%s.pbm", directory, name);
  FILE* f = fopen(path, "w"); assert(f);
  fprintf(f, "P1\n128 64\n");
  for (int y = 0; y < 64; ++y) {
    for (int x = 0; x < 128; ++x) fprintf(f, "%u ", !!(pixels[(y / 8) * 128 + x] & (1U << (y % 8))));
    fprintf(f, "\n");
  }
  fclose(f);
}

static uint8_t guarded[1056];
static uint8_t* pixels = guarded + 16;
static u8g2_t oled = {};
static const char* reviewDir = nullptr;

// Body content stays inside the margins and between the header and footer.
static void checkBody() {
  const Bounds body = bounds(pixels, 0, DisplayDiag::headerHeight, 128, DisplayDiag::footerTop + 1);
  if (!body.empty()) {
    assert(body.left >= DisplayDiag::margin && body.right <= DisplayDiag::right - 1);
    assert(body.top >= DisplayDiag::headerHeight + 1 && body.bottom <= DisplayDiag::footerTop - 1);
  }
  assert(bounds(pixels, 0, DisplayDiag::headerHeight, 128, DisplayDiag::headerHeight + 1).empty());
}
static void frame(const char* name, const char* title, unsigned page, DisplayDiag::Action action,
                  bool release, unsigned hold, void (*body)()) {
  memset(pixels, 0, 1024);
  DisplayDiag::begin(&oled);
  body();
  checkBody();
  DisplayDiag::drawHeader(&oled, title, page, 15);
  DisplayDiag::drawFooter(&oled, action, release, hold);
  DisplayDiag::end(&oled);
  // The header bar is solid at its corners' inner edge and the title is ink-free (inverted).
  assert(bounds(pixels, 0, 0, 128, DisplayDiag::headerHeight).left == 0);
  const Bounds footer = bounds(pixels, 0, DisplayDiag::footerTop, 128, 64);
  assert(!footer.empty() && footer.bottom <= 63);
  if (!hold) assert(footer.left >= DisplayDiag::margin && footer.right <= DisplayDiag::right - 1);
  for (int i = 0; i < 16; ++i) assert(guarded[i] == 0xa5 && guarded[1040 + i] == 0xa5);
  capture(pixels, reviewDir, name);
}

int main(int argc, char** argv) {
  memset(guarded, 0xa5, sizeof(guarded));
  reviewDir = argc > 1 ? argv[1] : nullptr;
  u8x8_display_info_t info = {};
  info.tile_width = 16; info.tile_height = 8;
  info.pixel_width = 128; info.pixel_height = 64;
  oled.u8x8.display_info = &info;
  u8g2_SetupBuffer(&oled, pixels, 8, u8g2_ll_hvline_vertical_top_lsb, U8G2_R0);

  frame("diag-00", "LIVE BUTTONS", 1, DisplayDiag::Action::None, false, 0, [] {
    const char* labels[] = {"GO", "B2", "Long label", "gj"};
    for (unsigned i = 0; i < 4; ++i) {
      DisplayHome::drawIndicator(&oled, i, labels[i], i == 1, 16, 24);
      char n[4]; snprintf(n, sizeof(n), "B%u", i + 1);
      u8g2_SetFont(&oled, u8g2_font_helvB08_tr);
      const int x = DisplayHome::margin + i * (DisplayHome::buttonWidth + DisplayHome::buttonGap);
      const auto m = DisplayHome::measure(&oled, n);
      u8g2_DrawStr(&oled, x + (DisplayHome::buttonWidth - m.width) / 2 - m.left, 51, n);
    }
  });
  frame("diag-01", "PRESS COUNT", 2, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "B1  GO", "4294967295", 4);
    DisplayDiag::drawRow(&oled, 1, "B2  Long label", "12", 4);
    DisplayDiag::drawRow(&oled, 2, "B3  ?", "0", 4);
    DisplayDiag::drawRow(&oled, 3, "B4  Stop", "7", 4);
  });
  frame("diag-02", "SYSTEM", 3, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Uptime", "1193h 02m 47s");
    DisplayDiag::drawRow(&oled, 1, "Firmware", "M5 / 0.5.0");
    DisplayDiag::drawRow(&oled, 2, "Free RAM", "209 KB");
  });
  frame("diag-03", "WI-FI", 4, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Status", "Not configured");
    DisplayDiag::drawRow(&oled, 1, "Network", "A-very-long-network-name-32-byte");
    DisplayDiag::drawRow(&oled, 2, "IP", "255.255.255.255");
  });
  frame("diag-04", "SIGNAL", 5, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawBars(&oled, 40, DisplayDiag::rowBaseline(0), DisplayDiag::signalBars(-61));
    DisplayDiag::drawRow(&oled, 0, "Signal", "-61 dBm");
    DisplayDiag::drawRow(&oled, 1, "Channel", "11");
    DisplayDiag::drawRow(&oled, 2, "Dropouts", "3");
  });
  frame("diag-05", "ADDRESSING", 6, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Mask", "255.255.255.255");
    DisplayDiag::drawRow(&oled, 1, "Router", "192.168.100.254");
    DisplayDiag::drawRow(&oled, 2, "DNS", "255.255.255.255");
  });
  frame("diag-06", "B1 Long label", 7, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawEntry(&oled, 0, 4, "1", "OSC", "Sent");
    DisplayDiag::drawEntry(&oled, 1, 4, "2", "MIDI", "No USB");
    DisplayDiag::drawEntry(&oled, 2, 4, "3", "UDP", "Off");
    DisplayDiag::drawEntry(&oled, 3, 4, "4", "OSC", "Bad address");
  });
  frame("diag-07", "B2", 8, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawMessage(&oled, 0, "Invalid config");
    DisplayDiag::drawMessage(&oled, 1, "Not active", u8g2_font_helvR08_tr);
  });
  frame("diag-10", "LAST SEND", 11, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Trigger", "B4  T4  MIDI");
    DisplayDiag::drawRow(&oled, 1, "Result", "Send failed");
    DisplayDiag::drawRow(&oled, 2, "Size", "1472 bytes");
  });
  frame("diag-11", "SEND TOTALS", 12, DisplayDiag::Action::None, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Sent", "4294967295");
    DisplayDiag::drawRow(&oled, 1, "Offline", "4294967295");
    DisplayDiag::drawRow(&oled, 2, "Errors", "2");
  });
  frame("diag-12a", "APP LINK", 13, DisplayDiag::Action::Renew, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Pairing", "118s left");
    DisplayDiag::drawPin(&oled, 4821UL);
  });
  frame("diag-12b", "APP LINK", 13, DisplayDiag::Action::Pair, false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Status", "Off (retry B3)");
    DisplayDiag::drawRow(&oled, 1, "Name", "CueLink-ABCD");
    DisplayDiag::drawRow(&oled, 2, "Pairing", "Closed");
  });
  frame("diag-13", "USB MIDI", 14, DisplayDiag::Action::None, false, 64, [] {
    DisplayDiag::drawRow(&oled, 0, "USB", "Not ready");
    DisplayDiag::drawRow(&oled, 1, "Queued", "16 / 16");
    DisplayDiag::drawRow(&oled, 2, "Off errors", "4294967295");
  });
  frame("diag-14a", "B1 T1 OSC 2/2", 15, DisplayDiag::Action::Next, false, 0, [] {
    const DisplayDiag::Mark marks[] = {DisplayDiag::Mark::Ok, DisplayDiag::Mark::Fail,
                                       DisplayDiag::Mark::Fail, DisplayDiag::Mark::None};
    DisplayDiag::drawEntry(&oled, 0, 4, "5", "255.255.255.255:65535", "", &marks[0]);
    DisplayDiag::drawEntry(&oled, 1, 4, "6", "192.168.1.20:9000", "", &marks[1]);
    DisplayDiag::drawEntry(&oled, 2, 4, "7", "Not set", "", &marks[2]);
    DisplayDiag::drawEntry(&oled, 3, 4, "8", "10.0.0.2:53000", "", &marks[3]);
  });
  frame("diag-14b", "B4 T2 MIDI", 15, DisplayDiag::Action::Next, true, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Send", "Note on 127  ch 16");
    DisplayDiag::drawRow(&oled, 1, "Result", "Queue full");
    DisplayDiag::drawRow(&oled, 2, "Last off", "127  Failed");
  });

  // Hold: at full progress the label is cut out of a solid bar and centred in it.
  for (unsigned hold : {32U, 128U}) {
    memset(pixels, 0, 1024);
    DisplayDiag::begin(&oled);
    DisplayDiag::drawFooter(&oled, DisplayDiag::Action::Next, false, hold);
    DisplayDiag::end(&oled);
    const int barTop = DisplayDiag::footerTop, barHeight = 64 - barTop;
    if (hold == 128) {
      Bounds label;  // Unlit pixels inside the bar = label ink.
      for (int y = barTop; y < 64; ++y) for (int x = 0; x < 128; ++x) {
        if (pixels[(y / 8) * 128 + x] & (1U << (y % 8))) continue;
        if (x < label.left) label.left = x;
        if (x > label.right) label.right = x;
        if (y < label.top) label.top = y;
        if (y > label.bottom) label.bottom = y;
      }
      assert(!label.empty() && label.bottom - label.top + 1 >= 7);
      assert(abs((label.left + label.right) - 127) <= 1);
      assert(abs((label.top + label.bottom) - (2 * barTop + barHeight - 1)) <= 1);
      assert(label.top > barTop && label.bottom < 63);  // Never touches the bar edges.
    } else {
      const Bounds fill = bounds(pixels, 0, barTop, 128, 64);
      assert(fill.left == 0 && fill.top == barTop && fill.bottom == 63);
    }
    capture(pixels, reviewDir, hold == 128 ? "diag-hold-full" : "diag-hold-part");
  }

  // Fitting never exceeds the space it was given, and marks truncation.
  char out[40];
  DisplayDiag::fit(&oled, "A-very-long-network-name-32-byte", 60, out);
  assert(strstr(out, "..") && DisplayDiag::inkWidth(&oled, out) <= 60);
  // Values that fit use the bold font (not a small fallback).
  DisplayDiag::fit(&oled, "255.255.255.255", 100, out);
  assert(oled.font == u8g2_font_helvB08_tr);
  DisplayDiag::fit(&oled, "OK", 60, out);
  assert(strcmp(out, "OK") == 0);
  assert(DisplayDiag::signalBars(-50) == 4 && DisplayDiag::signalBars(-90) == 0);
  puts("Diagnostics header, rows, fitting, footer, hold fill and framebuffer bounds passed.");
}
