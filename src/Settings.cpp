#include "Settings.h"

#include <Arduino.h>
#include <Preferences.h>

#include "Shooting.h"

static const char *TAG = "drop";

std::atomic<int> delayFirstDrop{456};
std::atomic<int> countDownStart{5};
std::atomic<int> dropSize{30};
std::atomic<int> dropCount{1};
std::atomic<int> interval{120};

// Keys in the "drop" preferences namespace
#define DELAY_FIRST_DROP_MS "FIRST_DR_MS"
#define COUNT_DOWN "COUNT_DOWN"
#define DROP_SIZE_MS "DR_SIZE_MS"
#define DROP_INTERVAL_MS "DR_INT_MS"
#define DROP_COUNT "DROP_COUNT"

static Preferences preferences;

void loadSettings()
{
  if (preferences.begin("drop", false))
  {
    delayFirstDrop = preferences.getInt(DELAY_FIRST_DROP_MS, 450);
    countDownStart = preferences.getInt(COUNT_DOWN, 5);
    dropSize = preferences.getInt(DROP_SIZE_MS, 25);
    interval = preferences.getInt(DROP_INTERVAL_MS, 120);
    dropCount = preferences.getInt(DROP_COUNT, 1);
  }
  else
  {
    ESP_LOGI(TAG, "no pref");
  }
  countDownValue = countDownStart.load();
  preferences.end();
}

void saveSettings()
{
  preferences.begin("drop", false);
  preferences.putInt(DELAY_FIRST_DROP_MS, delayFirstDrop);
  preferences.putInt(COUNT_DOWN, countDownStart);
  preferences.putInt(DROP_SIZE_MS, dropSize);
  preferences.putInt(DROP_INTERVAL_MS, interval);
  preferences.putInt(DROP_COUNT, dropCount);
  preferences.end();
}
