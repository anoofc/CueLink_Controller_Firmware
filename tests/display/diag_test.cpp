#include <assert.h>
#include <stdio.h>
#include <string.h>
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
  const Bounds body = bounds(pixels, 0, DisplayDiag::headerHeight, 128, DisplayDiag::footerTop - 1);
  if (!body.empty()) {
    assert(body.left >= DisplayDiag::margin && body.right <= DisplayDiag::right - 1);
    assert(body.top >= DisplayDiag::headerHeight + 1 && body.bottom <= DisplayDiag::footerTop - 2);
  }
  assert(bounds(pixels, 0, DisplayDiag::headerHeight, 128, DisplayDiag::headerHeight + 1).empty());
}
static void frame(const char* name, const char* title, unsigned page, const char* hint,
                  bool release, unsigned hold, void (*body)()) {
  memset(pixels, 0, 1024);
  DisplayDiag::begin(&oled);
  body();
  checkBody();
  DisplayDiag::drawHeader(&oled, title, page, 15);
  DisplayDiag::drawFooter(&oled, hint, release, hold);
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

  frame("diag-00", "LIVE BUTTONS", 1, "", false, 0, [] {
    const char* labels[] = {"GO", "B2", "Long label", "gj"};
    for (unsigned i = 0; i < 4; ++i) {
      DisplayHome::drawIndicator(&oled, i, labels[i], i == 1, 16, 24);
      char n[4]; snprintf(n, sizeof(n), "B%u", i + 1);
      u8g2_SetFont(&oled, u8g2_font_5x7_tr);
      const int x = DisplayHome::margin + i * (DisplayHome::buttonWidth + DisplayHome::buttonGap);
      const auto m = DisplayHome::measure(&oled, n);
      u8g2_DrawStr(&oled, x + (DisplayHome::buttonWidth - m.width) / 2 - m.left, 50, n);
    }
  });
  frame("diag-01", "SHORT PRESSES", 2, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "B1 GO", "4294967295");
    DisplayDiag::drawRow(&oled, 1, "B2 Long label", "12");
    DisplayDiag::drawRow(&oled, 2, "B3 ?", "0");
    DisplayDiag::drawRow(&oled, 3, "B4 Stop", "7");
  });
  frame("diag-02", "SYSTEM", 3, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Uptime", "1193h 02m 47s");
    DisplayDiag::drawRow(&oled, 1, "Firmware", "M5 / 0.5.0");
    DisplayDiag::drawRow(&oled, 2, "Free heap", "214560 B");
    DisplayDiag::drawRow(&oled, 3, "OLED", "0x3C");
  });
  frame("diag-03", "NETWORK", 4, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "State", "Not configured");
    DisplayDiag::drawRow(&oled, 1, "SSID", "A-very-long-network-name-32-byte");
    DisplayDiag::drawRow(&oled, 2, "IP", "255.255.255.255");
  });
  frame("diag-04", "SIGNAL", 5, "", false, 0, [] {
    DisplayDiag::drawBars(&oled, 32, DisplayDiag::rowBaseline(0), DisplayDiag::signalBars(-61));
    DisplayDiag::drawRow(&oled, 0, "RSSI", "-61 dBm");
    DisplayDiag::drawRow(&oled, 1, "Channel", "11");
    DisplayDiag::drawRow(&oled, 2, "Losses", "3");
  });
  frame("diag-05", "ADDRESSING", 6, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Mask", "255.255.255.255");
    DisplayDiag::drawRow(&oled, 1, "GW", "192.168.100.254");
    DisplayDiag::drawRow(&oled, 2, "DNS", "255.255.255.255");
  });
  frame("diag-06", "B1 Long label", 7, "", false, 0, [] {
    DisplayDiag::drawEntry(&oled, 0, "S1", "OSC  8/8 dest", "OK");
    DisplayDiag::drawEntry(&oled, 1, "S2", "MIDI 0/0 dest", "UF");
    DisplayDiag::drawEntry(&oled, 2, "S3", "UDP  1/2 dest", "off");
    DisplayDiag::drawEntry(&oled, 3, "S4", "empty", "");
  });
  frame("diag-07", "B2 ?", 8, "", false, 0, [] {
    DisplayDiag::drawMessage(&oled, 1, "Invalid config");
    DisplayDiag::drawMessage(&oled, 2, "Not activated", u8g2_font_5x7_tr);
  });
  frame("diag-10", "LAST SEND", 11, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Trigger", "B4 S4 MIDI");
    DisplayDiag::drawRow(&oled, 1, "Result", "Invalid/oversized cmd");
    DisplayDiag::drawRow(&oled, 2, "Size", "1472 B");
    DisplayDiag::drawRow(&oled, 3, "Src port", "65535");
  });
  frame("diag-11", "SEND COUNTERS", 12, "", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Submitted", "4294967295");
    DisplayDiag::drawRow(&oled, 1, "Offline drops", "4294967295");
    DisplayDiag::drawRow(&oled, 2, "Local fails", "0");
    DisplayDiag::drawRow(&oled, 3, "Config drops", "2");
  });
  frame("diag-12a", "APP LINK", 13, "B3 renew", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Status", "Discoverable");
    DisplayDiag::drawPin(&oled, 4821UL);
    DisplayDiag::drawRow(&oled, 3, "Window", "118s left");
  });
  frame("diag-12b", "APP LINK", 13, "B3 discover", false, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Status", "Off (retry B3)");
    DisplayDiag::drawRow(&oled, 1, "Device", "CueLink-ABCD");
    DisplayDiag::drawRow(&oled, 3, "Window", "closed");
  });
  frame("diag-13", "USB MIDI", 14, "", false, 64, [] {
    DisplayDiag::drawRow(&oled, 0, "USB", "Mounted, not ready");
    DisplayDiag::drawRow(&oled, 1, "Pending", "16/16");
    DisplayDiag::drawRow(&oled, 2, "Off failures", "0");
    DisplayDiag::drawRow(&oled, 3, "Off dropped", "1");
  });
  frame("diag-14a", "B1 S1 OSC D5-8", 15, "B3 next", false, 0, [] {
    DisplayDiag::drawEntry(&oled, 0, "5", "255.255.255.255:65535", "OK");
    DisplayDiag::drawEntry(&oled, 1, "6", "192.168.1.20:9000", "PT");
    DisplayDiag::drawEntry(&oled, 2, "7", "invalid/unset", "CF");
    DisplayDiag::drawEntry(&oled, 3, "8", "10.0.0.2:53000", "--");
  });
  frame("diag-14b", "B4 S2 MIDI", 15, "B3 next", true, 0, [] {
    DisplayDiag::drawRow(&oled, 0, "Msg", "Pulse ch16 127/127");
    DisplayDiag::drawRow(&oled, 1, "Result", "USB MIDI unavailable");
    DisplayDiag::drawRow(&oled, 2, "Note off", "ch16 note 127");
    DisplayDiag::drawRow(&oled, 3, "Off result", "Local submission");
  });

  // Fitting never exceeds the space it was given, and marks truncation.
  char out[40];
  DisplayDiag::fit(&oled, "A-very-long-network-name-32-byte", 60, out);
  assert(strstr(out, "..") && DisplayDiag::inkWidth(&oled, out) <= 60);
  DisplayDiag::fit(&oled, "OK", 60, out);
  assert(strcmp(out, "OK") == 0);
  assert(DisplayDiag::signalBars(-50) == 4 && DisplayDiag::signalBars(-90) == 0);
  puts("Diagnostics header, rows, fitting, footer, hold fill and framebuffer bounds passed.");
}
