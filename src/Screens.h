#pragma once

#include <atomic>

#include "NextionDisplay.h"

// Pages and components of the Nextion project (HMI/Drop_catcher), and the
// behaviour of the configure page.

// Pages
#define CONFIGURE_PAGE 1
#define COUNTDOWN_PAGE 2
#define PURGE_PAGE 3
#define PRESETS_PAGE 4

// Component ids of the fields on the "configure" page
#define DELAY_FIELD 2
#define INTERVAL_FIELD 3
#define DROPCOUNT_FIELD 4
#define DROPSIZE_FIELD 5
#define COUNTDOWN_FIELD 6
// Button of the "configure" page that opens the presets page
#define PRESETS_BUTTON 8

// Component ids of the "presets" page: slot buttons b0..b7 are ids 1 to 8.
#define FIRST_SLOT_BUTTON 1
#define MODE_BUTTON 9
#define BACK_BUTTON 10

extern const nextion::Number delayFirstDropField;
extern const nextion::Number countDownField;
extern const nextion::Number dropSizeField;
extern const nextion::Number dropCountField;
extern const nextion::Number intervalField;

// Page "countdown"
extern const nextion::Number runningCountDownField;

// Text area "help" of the "configure" and "presets" pages (not yet on the
// "purge" page: the purge help is lost until it is added there).
extern const nextion::Text helpText;
extern const char *const HELP_PURGE;

// Page shown and field selected: written by loop(), read by the encoder task.
extern std::atomic<int> currentPage;
extern std::atomic<int> selectedField;

// Loads the configure page with the current settings, selection and help.
void showConfigurePage();

// Writes the help of the configure page: the sweep when it is on, otherwise
// the selected field.
void showHelp();

// Presets page: touch requests, handled by the state machine.
extern std::atomic<bool> presetsRequested; // presets button touched
extern std::atomic<bool> presetsClosed;    // back touched, or a preset loaded
// Slot loaded from the presets page (-1: none), shown on the configure page.
extern std::atomic<int> loadedPreset;

// Loads the presets page in load mode, with the summary of each slot.
void showPresetsPage();

// Touch handler, called from loop() through nextion::processEvents().
void onDisplayTouch(uint8_t page, uint8_t component, bool pressed);
