#pragma once

// Presets: 8 slots holding the settings of the sequence (flash delay, drop
// size, drop count, interval), stored in flash. The countdown is not part of
// a preset. Loading a preset makes it the current settings.

const int PRESET_COUNT = 8;

void presetsSetup();

bool presetIsEmpty(int slot);

// Writes the current settings to the slot.
void savePreset(int slot);

// Copies the slot into the current settings and saves them. Returns false if
// the slot is empty.
bool loadPreset(int slot);

// Short summary for the slot button, e.g. "3 : T30 N2 I120 D456" or "3 : vide".
void describePreset(int slot, char *buffer, int size);
