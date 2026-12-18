#include "Presets.h"

#include <Arduino.h>
#include <Preferences.h>

#include "Settings.h"

static const char *TAG = "drop";

// Stored as a blob per slot ("p0".."p7") in the "presets" namespace. Bump the
// version when the layout changes: older blobs are then read as empty.
static const uint8_t PRESET_VERSION = 1;

struct Preset
{
  uint8_t version;
  int32_t delayFirstDrop;
  int32_t dropSize;
  int32_t dropCount;
  int32_t interval;
};

static Preset presets[PRESET_COUNT];

static void presetKey(int slot, char *key)
{
  snprintf(key, 4, "p%d", slot);
}

void presetsSetup()
{
  Preferences preferences;
  preferences.begin("presets", true);
  for (int slot = 0; slot < PRESET_COUNT; slot++)
  {
    char key[4];
    presetKey(slot, key);
    Preset preset{};
    if (preferences.getBytesLength(key) == sizeof(Preset))
    {
      preferences.getBytes(key, &preset, sizeof(Preset));
    }
    if (preset.version != PRESET_VERSION)
    {
      preset = Preset{};
    }
    presets[slot] = preset;
  }
  preferences.end();
}

static bool validSlot(int slot)
{
  return slot >= 0 && slot < PRESET_COUNT;
}

bool presetIsEmpty(int slot)
{
  return !validSlot(slot) || presets[slot].version != PRESET_VERSION;
}

void savePreset(int slot)
{
  if (!validSlot(slot))
  {
    return;
  }
  Preset preset{PRESET_VERSION, delayFirstDrop, dropSize, dropCount, interval};
  presets[slot] = preset;
  char key[4];
  presetKey(slot, key);
  Preferences preferences;
  preferences.begin("presets", false);
  preferences.putBytes(key, &preset, sizeof(Preset));
  preferences.end();
  ESP_LOGI(TAG, "Preset %d saved: size %d, count %d, interval %d, delay %d", slot + 1, preset.dropSize,
           preset.dropCount, preset.interval, preset.delayFirstDrop);
}

bool loadPreset(int slot)
{
  if (presetIsEmpty(slot))
  {
    return false;
  }
  const Preset &preset = presets[slot];
  delayFirstDrop = preset.delayFirstDrop;
  dropSize = preset.dropSize;
  dropCount = preset.dropCount;
  interval = preset.interval;
  saveSettings();
  ESP_LOGI(TAG, "Preset %d loaded: size %d, count %d, interval %d, delay %d", slot + 1, preset.dropSize,
           preset.dropCount, preset.interval, preset.delayFirstDrop);
  return true;
}

void describePreset(int slot, char *buffer, int size)
{
  if (presetIsEmpty(slot))
  {
    snprintf(buffer, size, "%d : vide", slot + 1);
    return;
  }
  const Preset &preset = presets[slot];
  snprintf(buffer, size, "%d : T%d N%d I%d D%d", slot + 1, preset.dropSize, preset.dropCount, preset.interval,
           preset.delayFirstDrop);
}
