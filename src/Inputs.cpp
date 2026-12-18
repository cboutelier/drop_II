#include "Inputs.h"

#include <ESPRotary.h>
#include <algorithm>

#include "Config.h"
#include "Screens.h"
#include "Settings.h"
#include "ShotSequencer.h"
#include "Shooting.h"
#include "Sweep.h"

static const char *TAG = "drop";

std::atomic<bool> launchPressed{false};
std::atomic<bool> encoderChanged{false};
std::atomic<bool> purgeRequested{false};

OneButton launchButton;
static ESPRotary encoder;

TaskHandle_t encoderTaskHandle;
TaskHandle_t launchButtonTaskHandle;

//-------------------------------------------------- ENCODER -----------------------------

// Adds delta to a setting, kept within [minValue, maxValue], and shows it.
static void adjustSetting(std::atomic<int> &setting, int delta, int minValue, int maxValue, const nextion::Number &field)
{
  int value = std::min(maxValue, std::max(minValue, setting.load() + delta));
  setting = value;
  field.setValue(value);
}

static void onEncoderChanged(ESPRotary &r)
{
  // With speedup, a fast turn moves the position by several units at once.
  static int lastPosition = 0;
  int position = r.getPosition();
  int delta = position - lastPosition;
  lastPosition = position;
  if (delta == 0)
  {
    return;
  }

  if (currentPage != CONFIGURE_PAGE)
  {
    ESP_LOGD(TAG, "Encoder changed");
    encoderChanged = true;
    return;
  }

  ESP_LOGD(TAG, "Encoder %+d", delta);
  // Counts move one by one, even on a fast turn.
  int step = delta > 0 ? 1 : -1;

  if (sweepEditingStep)
  {
    sweepAdjustStep(step);
    return;
  }
  switch (selectedField)
  {
  case DELAY_FIELD:
    adjustSetting(delayFirstDrop, delta, 0, SETTING_MAX, delayFirstDropField);
    break;
  case COUNTDOWN_FIELD:
    adjustSetting(countDownStart, step, 0, SETTING_MAX, countDownField);
    countDownValue = countDownStart.load();
    break;
  case DROPSIZE_FIELD:
    adjustSetting(dropSize, delta, MIN_DROP_SIZE, SETTING_MAX, dropSizeField);
    break;
  case DROPCOUNT_FIELD:
    adjustSetting(dropCount, step, 1, shot::MAX_DROPS, dropCountField);
    break;
  case INTERVAL_FIELD:
    adjustSetting(interval, delta, MIN_INTERVAL, SETTING_MAX, intervalField);
    break;
  default:
    break;
  }
}

static void encoderTask(void *)
{
  ESP_LOGD(TAG, "%s running on core %d", pcTaskGetName(NULL), xPortGetCoreID());
  for (;;)
  {
    // ESPRotary polls the pins: poll often enough not to miss steps.
    encoder.loop();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

//-------------------------------------------------- LAUNCH BUTTON -----------------------------

static void launchButtonTask(void *)
{
  ESP_LOGD(TAG, "%s running on core %d", pcTaskGetName(NULL), xPortGetCoreID());
  for (;;)
  {
    launchButton.tick();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void buttonClick()
{
  ESP_LOGI(TAG, "Launch button clicked");
  launchPressed = true;
}

//-------------------------------------------------- SETUP -----------------------------

void inputsSetup()
{
  encoder.begin(ROTARY_ENCODER_DT_PIN, ROTARY_ENCODER_CLK_PIN, CLICKS_PER_STEP);
  encoder.setChangedHandler(onEncoderChanged);
  // Turning fast moves the millisecond settings by 5 per click.
  encoder.enableSpeedup(true);
  xTaskCreatePinnedToCore(encoderTask, "encoder", TASK_STACK_SIZE, NULL, 2, &encoderTaskHandle, 0);

  launchButton.setup(LAUNCH_BUTTON_PIN, INPUT_PULLUP, true);
  // Click and long press actions are set by each state (Controller).
  // With a double click attached, a single click is reported 400 ms after
  // the release (OneButton waits for a possible second click).
  launchButton.attachDoubleClick(sweepToggle);
  xTaskCreatePinnedToCore(launchButtonTask, "launch_button", TASK_STACK_SIZE, NULL, 2, &launchButtonTaskHandle, 1);
}
