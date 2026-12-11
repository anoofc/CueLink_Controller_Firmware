#include "serial_log.h"
#include "display.h"
#include "display_home.h"
#include "display_diag.h"

#include <Arduino.h>
#include <Wire.h>
#include <stdio.h>
#include <string.h>
#include "pins.h"

void Display::begin() {
  if (available_) return;  // Never restart the boot sequence on an initialized display.
  if (!Wire.begin(Pins::sda, Pins::scl)) {
    FirmwareSerial.println("[OLED] I2C initialization failed; continuing without display.");
    return;
  }
  Wire.setClock(400000);
  Wire.setTimeOut(5);  // Bound a failed bus transaction if a display disconnects.
  uint8_t detectedAddress = 0;
  for (const uint8_t address : {0x3C, 0x3D}) {
    Wire.beginTransmission(address);
    const bool found = Wire.endTransmission() == 0;
    FirmwareSerial.printf("[OLED] 0x%02X: %s\n", address, found ? "ACK" : "no ACK");
    if (found && detectedAddress == 0) detectedAddress = address;
  }
  if (!detectedAddress) {
    FirmwareSerial.println("[OLED] Missing; continuing with buttons and serial.");
    return;
  }

  // U8g2's GPIO init configures its explicit SDA/SCL pins as outputs before
  // calling Wire.begin(). In Arduino-ESP32 2.x, Wire.begin() returns early if
  // already initialized, leaving those pins detached from hardware I2C.
  // Release the probe bus so U8g2's Wire.begin() restores the pin routing.
  Wire.end();
  FirmwareSerial.println("[OLED] Initializing SSD1306...");
  // U8g2 expects the 7-bit I2C address shifted left by one.
  oled_.setI2CAddress(detectedAddress << 1);
  oled_.setBusClock(400000);
  // The constructor supplies GPIO6/GPIO5 explicitly to U8g2's Wire.begin().
  oled_.begin();
  Wire.setTimeOut(5);
  address_ = detectedAddress;
  available_ = true;
  boot_.arm();
  lastFrameAt_ = millis() - DisplayBoot::frameMs;  // First update can draw immediately.
  FirmwareSerial.printf("[OLED] SSD1306 initialized at 0x%02X\n", detectedAddress);
}

void Display::logStatus() const {
  if (available_) FirmwareSerial.printf("[OLED] Initialized at 0x%02X; SDA=5 SCL=6\n", address_);
  else FirmwareSerial.println("[OLED] Unavailable; buttons remain active.");
}

// Short, plain-word result for the OLED (serial logs keep Commands::resultText).
// "Sent" means accepted for local transmission; delivery is never confirmed.
static const char* shortResult(Commands::Result result) {
  switch (result) {
    case Commands::Result::None: return "--";
    case Commands::Result::Submitted: return "Sent";
    case Commands::Result::Partial: return "Partial";
    case Commands::Result::WifiUnavailable: return "No Wi-Fi";
    case Commands::Result::UsbUnavailable: return "No USB";
    case Commands::Result::InvalidConfiguration: return "Bad config";
    case Commands::Result::InvalidDestination: return "Bad address";
    case Commands::Result::InvalidCommand: return "Bad command";
    case Commands::Result::LocalFailure: return "Send failed";
    case Commands::Result::SchedulerFull: return "Queue full";
  }
  return "Error";
}

void Display::draw(const ButtonController& buttons, const Network& network,
                    const Commands& commands, const AppConnection& app, uint32_t now) {
  oled_.clearBuffer();
  char text[32];
  const uint32_t hold = buttons.holdElapsed(now);
  if (buttons.mode() == Mode::Run) {
    // One line: the IP when connected, otherwise only the connection state.
    const char* status = "Offline";
    switch (network.state()) {
      case Network::State::Connected: status = "Connected"; break;
      case Network::State::Connecting: status = "Connecting..."; break;
      case Network::State::Reconnecting: status = "Reconnecting..."; break;
      default: break;
    }
    if (network.connected() && uint32_t(network.ip()) != 0) {
      snprintf(text, sizeof(text), "%s", network.ip().toString().c_str());
      status = text;
    }
    const char* labels[DisplayHome::buttonCount];
    uint8_t pressed = 0;
    for (uint8_t i = 0; i < ButtonController::count; ++i) {
      labels[i] = commands.buttonValid(i) ? commands.mapping(i).label : "?";
      if (buttons.pressed(i)) pressed |= 1U << i;
    }
    char feedback[32] = {};
    if (buttons.waitingForRelease()) snprintf(feedback, sizeof(feedback), "Release buttons");
    else if (commands.feedbackActive()) commands.feedback(feedback, sizeof(feedback));
    DisplayHome::draw(oled_.getU8g2(), status, labels, pressed, feedback,
                      (hold * unsigned(DisplayHome::width)) / ButtonController::holdMs);
    return;
  }

  // Diagnostics: same pages, controls and data; large readable rows, fewer items.
  u8g2_t* u8g2 = oled_.getU8g2();
  DisplayDiag::begin(u8g2);
  const uint8_t page = buttons.page();
  char title[24], value[40];
  DisplayDiag::Action action = DisplayDiag::Action::None;
  snprintf(title, sizeof(title), "DIAGNOSTICS");

  if (page == 0) {
    snprintf(title, sizeof(title), "LIVE BUTTONS");
    for (uint8_t i = 0; i < ButtonController::count; ++i) {
      DisplayHome::drawIndicator(u8g2, i, commands.buttonValid(i) ? commands.mapping(i).label : "?",
                                 buttons.pressed(i), 16, 24);
      snprintf(value, sizeof(value), "B%u", i + 1);
      u8g2_SetFont(u8g2, u8g2_font_helvB08_tr);
      const int x = DisplayHome::margin + i * (DisplayHome::buttonWidth + DisplayHome::buttonGap);
      const DisplayHome::TextMetrics m = DisplayHome::measure(u8g2, value);
      u8g2_DrawStr(u8g2, x + (DisplayHome::buttonWidth - m.width) / 2 - m.left, 51, value);
    }
  } else if (page == 1) {
    // Counters are run-mode short events only; navigation never increments them.
    snprintf(title, sizeof(title), "PRESS COUNT");
    for (uint8_t i = 0; i < ButtonController::count; ++i) {
      snprintf(text, sizeof(text), "B%u  %.10s", i + 1, commands.buttonValid(i) ? commands.mapping(i).label : "?");
      snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(buttons.shortPresses(i)));
      DisplayDiag::drawRow(u8g2, i, text, value, 4);
    }
  } else if (page == 2) {
    snprintf(title, sizeof(title), "SYSTEM");
    const uint64_t seconds = uptimeMs_ / 1000;
    snprintf(value, sizeof(value), "%luh %02lum %02lus",
             static_cast<unsigned long>(seconds / 3600),
             static_cast<unsigned long>((seconds / 60) % 60),
             static_cast<unsigned long>(seconds % 60));
    DisplayDiag::drawRow(u8g2, 0, "Uptime", value);
    DisplayDiag::drawRow(u8g2, 1, "Firmware", firmwareVersion);
    snprintf(value, sizeof(value), "%lu KB", static_cast<unsigned long>(ESP.getFreeHeap() / 1024));
    DisplayDiag::drawRow(u8g2, 2, "Free RAM", value);
  } else if (page == 3) {
    snprintf(title, sizeof(title), "WI-FI");
    DisplayDiag::drawRow(u8g2, 0, "Status", network.stateText());
    // SSIDs are at most 32 bytes. Replace non-ASCII/control bytes; the row
    // shrinks the font or marks truncation with ".." when it cannot fit.
    char name[33] = {};
    const char* source = network.ssid();
    uint8_t length = 0;
    while (length < 32 && source[length]) {
      const uint8_t ch = static_cast<uint8_t>(source[length]);
      name[length++] = ch >= 32 && ch <= 126 ? char(ch) : '?';
    }
    DisplayDiag::drawRow(u8g2, 1, "Network", name[0] ? name : "--");
    snprintf(value, sizeof(value), "%s", network.connected() ? network.ip().toString().c_str() : "--");
    DisplayDiag::drawRow(u8g2, 2, "IP", value);
  } else if (page == 4) {
    snprintf(title, sizeof(title), "SIGNAL");
    if (network.connected()) {
      snprintf(value, sizeof(value), "%ld dBm", static_cast<long>(network.rssi()));
      DisplayDiag::drawBars(u8g2, 40, DisplayDiag::rowBaseline(0),
                            DisplayDiag::signalBars(static_cast<long>(network.rssi())));
    } else snprintf(value, sizeof(value), "--");
    DisplayDiag::drawRow(u8g2, 0, "Signal", value);
    if (network.connected()) snprintf(value, sizeof(value), "%u", network.channel());
    else snprintf(value, sizeof(value), "--");
    DisplayDiag::drawRow(u8g2, 1, "Channel", value);
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(network.losses()));
    DisplayDiag::drawRow(u8g2, 2, "Dropouts", value);
  } else if (page == 5) {
    snprintf(title, sizeof(title), "ADDRESSING");
    snprintf(value, sizeof(value), "%s", network.connected() ? network.subnet().toString().c_str() : "--");
    DisplayDiag::drawRow(u8g2, 0, "Mask", value);
    snprintf(value, sizeof(value), "%s", network.connected() ? network.gateway().toString().c_str() : "--");
    DisplayDiag::drawRow(u8g2, 1, "Router", value);
    snprintf(value, sizeof(value), "%s", network.connected() ? network.dns().toString().c_str() : "--");
    DisplayDiag::drawRow(u8g2, 2, "DNS", value);
  } else if (page < 10) {
    const uint8_t button = page - 6;
    const auto& mapping = commands.mapping(button);
    const bool valid = commands.buttonValid(button);
    snprintf(title, sizeof(title), "B%u %.12s", button + 1, valid ? mapping.label : "");
    if (!valid) {
      DisplayDiag::drawMessage(u8g2, 0, "Invalid config");
      DisplayDiag::drawMessage(u8g2, 1, "Not active", u8g2_font_helvR08_tr);
    } else if (!mapping.count) {
      DisplayDiag::drawMessage(u8g2, 1, "No triggers");
    } else for (uint8_t slot = 0; slot < mapping.count && slot < 4; ++slot) {
      char index[4];
      snprintf(index, sizeof(index), "%u", slot + 1);
      const auto& trigger = mapping.triggers[slot];
      const auto& report = commands.report(button, slot);
      DisplayDiag::drawEntry(u8g2, slot, 4, index, Command::protocolText(trigger.protocol()),
                             trigger.enabled() ? shortResult(report.result) : "Off");
    }
  } else if (page == 10) {
    // Results describe local submission only; delivery is never confirmed.
    snprintf(title, sizeof(title), "LAST SEND");
    const auto& last = commands.last();
    if (last.result == Commands::Result::None) {
      DisplayDiag::drawMessage(u8g2, 1, "Nothing sent yet", u8g2_font_helvB08_tr);
    } else {
      snprintf(value, sizeof(value), "B%u T%u  %s", last.button + 1, last.slot + 1,
               Command::protocolText(last.protocol));
      DisplayDiag::drawRow(u8g2, 0, "Trigger", value);
      DisplayDiag::drawRow(u8g2, 1, "Result", shortResult(last.result));
      snprintf(value, sizeof(value), "%u bytes", static_cast<unsigned>(last.length));
      DisplayDiag::drawRow(u8g2, 2, "Size", value);
    }
  } else if (page == 11) {
    snprintf(title, sizeof(title), "SEND TOTALS");
    const auto& counts = commands.counts();
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(counts.submitted));
    DisplayDiag::drawRow(u8g2, 0, "Sent", value);
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(counts.offline));
    DisplayDiag::drawRow(u8g2, 1, "Offline", value);
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(counts.localFailures + counts.invalid));
    DisplayDiag::drawRow(u8g2, 2, "Errors", value);
  } else if (page == ButtonController::appConnectionPage) {
    snprintf(title, sizeof(title), "APP LINK");
    const unsigned long remaining = app.remainingSeconds(now);
    if (app.authorizationOpen() && !app.authenticated()) {
      snprintf(value, sizeof(value), "%lus left", remaining);
      DisplayDiag::drawRow(u8g2, 0, "Pairing", remaining ? value : "Open");
      DisplayDiag::drawPin(u8g2, static_cast<unsigned long>(app.passkey()));
    } else {
      DisplayDiag::drawRow(u8g2, 0, "Status", app.authenticated() ? "Paired" : app.stateText());
      DisplayDiag::drawRow(u8g2, 1, "Name", app.name());
      if (remaining) snprintf(value, sizeof(value), "%lus left", remaining);
      DisplayDiag::drawRow(u8g2, 2, "Pairing", remaining ? value : "Closed");
    }
    action = remaining ? DisplayDiag::Action::Renew : DisplayDiag::Action::Pair;
  } else if (page == ButtonController::usbMidiPage) {
    snprintf(title, sizeof(title), "USB MIDI");
    DisplayDiag::drawRow(u8g2, 0, "USB", commands.midi().ready() ? "Ready" :
                         commands.midi().mounted() ? "Not ready" : "Unplugged");
    snprintf(value, sizeof(value), "%u / 16", static_cast<unsigned>(commands.midi().pendingCount()));
    DisplayDiag::drawRow(u8g2, 1, "Queued", value);
    snprintf(value, sizeof(value), "%lu", static_cast<unsigned long>(commands.midi().releaseFailures() +
                                                                    commands.midi().droppedReleases()));
    DisplayDiag::drawRow(u8g2, 2, "Off errors", value);
  } else {
    const uint8_t button = triggerDetail_ / 8, slot = (triggerDetail_ / 2) % 4, half = triggerDetail_ % 2;
    const auto& mapping = commands.mapping(button);
    action = DisplayDiag::Action::Next;
    if (!commands.buttonValid(button) || slot >= mapping.count) {
      snprintf(title, sizeof(title), "B%u T%u", button + 1, slot + 1);
      DisplayDiag::drawMessage(u8g2, 1, "Not set up");
    } else {
      const auto& trigger = mapping.triggers[slot];
      const auto& report = commands.report(button, slot);
      if (trigger.protocol() == Command::Protocol::UsbMidi) {
        snprintf(title, sizeof(title), "B%u T%u  MIDI", button + 1, slot + 1);
        const auto* message = trigger.midi();
        const char* type = "?";
        if (message) switch (message->type) {
          case Midi::Type::NotePulse: type = "Note"; break;
          case Midi::Type::NoteOn: type = "Note on"; break;
          case Midi::Type::NoteOff: type = "Note off"; break;
          case Midi::Type::ControlChange: type = "CC"; break;
          case Midi::Type::ProgramChange: type = "PC"; break;
        }
        // Program numbers stay 0-based, matching development settings/wire data.
        if (message && message->type == Midi::Type::ProgramChange)
          snprintf(value, sizeof(value), "PC %u  ch %u", message->data1, message->channel);
        else snprintf(value, sizeof(value), "%s %u  ch %u", type, message ? message->data1 : 0,
                      message ? message->channel : 0);
        DisplayDiag::drawRow(u8g2, 0, "Send", value);
        DisplayDiag::drawRow(u8g2, 1, "Result", shortResult(report.result));
        const auto& release = commands.midi().lastRelease();
        if (release.valid) {
          snprintf(value, sizeof(value), "%u  %s", release.note,
                   release.result == Midi::Result::Submitted ? "Sent" : "Failed");
          DisplayDiag::drawRow(u8g2, 2, "Last off", value);
        }
      } else {
        const auto destinations = commands.destinations(button, slot);
        if (destinations.count > 4)
          snprintf(title, sizeof(title), "B%u T%u  %s  %u/2", button + 1, slot + 1,
                   Command::protocolText(trigger.protocol()), half + 1);
        else snprintf(title, sizeof(title), "B%u T%u  %s", button + 1, slot + 1,
                      Command::protocolText(trigger.protocol()));
        if (!destinations.count) DisplayDiag::drawMessage(u8g2, 1, "No destinations", u8g2_font_helvB08_tr);
        else if (half * 4 >= destinations.count) DisplayDiag::drawMessage(u8g2, 1, "No more destinations", u8g2_font_helvR08_tr);
        for (uint8_t row = 0; row < 4; ++row) {
          const uint8_t index = half * 4 + row;
          if (index >= destinations.count) continue;
          const auto& destination = destinations.items[index];
          char number[4];
          snprintf(number, sizeof(number), "%u", index + 1);
          Command::IPv4 ip;
          if (Command::validateDestination(destination, ip) == Command::DestinationStatus::Valid) {
            snprintf(text, sizeof(text), "%u.%u.%u.%u:%lu", ip.octets[0], ip.octets[1], ip.octets[2], ip.octets[3],
                     static_cast<unsigned long>(destination.port));
          } else snprintf(text, sizeof(text), "Not set");
          const Commands::Result result = report.destinations[index];
          const DisplayDiag::Mark mark = result == Commands::Result::None ? DisplayDiag::Mark::None :
              result == Commands::Result::Submitted ? DisplayDiag::Mark::Ok : DisplayDiag::Mark::Fail;
          DisplayDiag::drawEntry(u8g2, row, 4, number, text, "", &mark);
        }
      }
    }
  }

  DisplayDiag::drawHeader(u8g2, title, page + 1, ButtonController::pageCount);
  // B4 hold turns the footer into a labelled progress bar; the release gate replaces it.
  DisplayDiag::drawFooter(u8g2, action, buttons.waitingForRelease(),
                          hold ? (hold * unsigned(DisplayHome::width)) / ButtonController::holdMs : 0);
  DisplayDiag::end(u8g2);
}

void Display::update(const ButtonController& buttons, const Network& network,
                     const Commands& commands, const AppConnection& app, uint32_t now) {
  uptimeMs_ += uint32_t(now - previousTick_);
  previousTick_ = now;
  if (!available_) return;
  const bool bootFinished = boot_.advance(now);
  if (bootFinished) {
    // Replace any partly-sent boot frame with a complete, freshly sampled live
    // frame. Clearing its buffer and sending all eight rows removes old pixels.
    sending_ = false;
    hasFrame_ = false;
  }
  if (!sending_) {
    if (!bootFinished && uint32_t(now - lastFrameAt_) < DisplayBoot::frameMs) return;  // 25 FPS.
    lastFrameAt_ = now;
    renderingBoot_ = boot_.ownsDisplay();
    if (renderingBoot_) DisplayBoot::draw(oled_.getU8g2(), boot_.elapsed(now));
    else draw(buttons, network, commands, app, now);
    // Skip identical frames while preserving the bounded tile-row transfer.
    if (memcmp(previousFrame_, oled_.getBufferPtr(), sizeof(previousFrame_)) == 0 && hasFrame_) return;
    memcpy(previousFrame_, oled_.getBufferPtr(), sizeof(previousFrame_));
    hasFrame_ = true;
    nextRow_ = 0;
    sending_ = true;
  }
  // One 128-byte tile row per loop: sample buttons between short I2C transfers.
  oled_.updateDisplayArea(0, nextRow_, 16, 1);
  if (++nextRow_ == 8) {
    sending_ = false;
    if (renderingBoot_) boot_.firstFrameDisplayed(millis());
  }
}
