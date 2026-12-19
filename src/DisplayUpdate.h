#pragma once

// Display update over WiFi: holding the launch button at power-up starts a
// WiFi access point with a web page. The .tft file chosen on that page is
// streamed to the Nextion display (upload protocol v1.1, whmi-wri), chunk by
// chunk, without being stored on the ESP32. The ESP32 restarts at the end.
//
// The radio is only on in this mode, never during a shooting session.

// True if the launch button is held at power-up.
bool displayUpdateRequested();

// Runs the update mode. Never returns: the ESP32 restarts after a successful
// upload; after a failure the page stays available for another attempt.
[[noreturn]] void runDisplayUpdate();
