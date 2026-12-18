#pragma once

#include <atomic>

// Shot settings, adjusted with the encoder and kept in non-volatile memory.
//
// Atomic: written by the encoder task, read by the countdown task and loop(),
// on both cores.

extern std::atomic<int> delayFirstDrop; // ms from the end of the first drop to the flash
extern std::atomic<int> countDownStart; // s
extern std::atomic<int> dropSize;       // ms the valve stays open
extern std::atomic<int> dropCount;
extern std::atomic<int> interval;       // ms between two drops

// Lower bounds of the settings, and no upper bound (except the drop count,
// limited by the sequencer).
const int SETTING_MAX = 99999;
const int MIN_DROP_SIZE = 20;

void loadSettings();
void saveSettings();
