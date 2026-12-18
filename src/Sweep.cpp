#include "Sweep.h"

#include <Arduino.h>
#include <algorithm>

#include "Screens.h"
#include "Settings.h"

static const char *TAG = "drop";

static const int MAX_SWEEP_STEP = 100; // ms

std::atomic<bool> sweepActive{false};
std::atomic<bool> sweepEditingStep{false};
std::atomic<int> sweepStep{1};

void sweepToggle()
{
  if (currentPage != CONFIGURE_PAGE)
  {
    return;
  }
  bool active = !sweepActive;
  sweepActive = active;
  sweepEditingStep = active;
  ESP_LOGI(TAG, "Sweep %s, step %+d ms", active ? "on" : "off", sweepStep.load());
  showHelp();
}

void sweepAdjustStep(int delta)
{
  int step = sweepStep + delta;
  // Skip 0: crossing it goes from +1 to -1 and back.
  if (step == 0)
  {
    step = delta > 0 ? 1 : -1;
  }
  sweepStep = std::min(MAX_SWEEP_STEP, std::max(-MAX_SWEEP_STEP, step));
  showHelp();
}

void sweepStopEditing()
{
  sweepEditingStep = false;
}

void sweepAfterShot()
{
  if (!sweepActive)
  {
    return;
  }
  int value = std::min(SETTING_MAX, std::max(MIN_INTERVAL, interval + sweepStep));
  interval = value;
  saveSettings();
  ESP_LOGI(TAG, "Sweep: interval now %d ms", value);
}

void sweepDescribe(char *buffer, int size)
{
  if (sweepEditingStep)
  {
    snprintf(buffer, size, "Balayage intervalle : %+d ms par tir. Tourner : regler le pas. Double-clic : arret.",
             sweepStep.load());
  }
  else
  {
    snprintf(buffer, size, "Balayage intervalle actif : %+d ms par tir. Double-clic : arret.", sweepStep.load());
  }
}
