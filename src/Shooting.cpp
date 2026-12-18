#include "Shooting.h"

#include "Audio.h"
#include "Config.h"
#include "Screens.h"
#include "Settings.h"
#include "ShotSequencer.h"

static const char *TAG = "drop";

static const int cameraPulseWidth = 2500; // ms
static const int flashPulseWidth = 10;    // ms

std::atomic<int> countDownValue{0};

TaskHandle_t countdownTaskHandle;
TaskHandle_t cameraTaskHandle;

static void countdownTask(void *)
{
  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    // The camera opens 1 s before the drop. With a countdown of 0 or 1, the
    // loop below never reaches 1, so open it right away.
    if (countDownValue <= 1)
    {
      ESP_LOGI(TAG, "Camera fire");
      xTaskNotify(cameraTaskHandle, 0, eSetValueWithOverwrite);
    }

    while (countDownValue > 0)
    {
      vTaskDelay(pdMS_TO_TICKS(1000));

      int remaining = --countDownValue;
      playCountdown(remaining);
      runningCountDownField.setValue(remaining);
      ESP_LOGD(TAG, "Countdown: %d", remaining);
      if (remaining == 1)
      {
        ESP_LOGI(TAG, "Camera fire");
        xTaskNotify(cameraTaskHandle, 0, eSetValueWithOverwrite);
      }
    }

    shot::Settings settings;
    settings.dropSizeMs = dropSize;
    settings.intervalMs = interval;
    settings.dropCount = dropCount;
    settings.flashDelayMs = delayFirstDrop;
    settings.flashPulseMs = flashPulseWidth;
    shot::start(settings);
  }
}

static void cameraTask(void *)
{
  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "Trigger camera (%d ms)", cameraPulseWidth);
    gpio_set_level(CAMERA_OUTPUT, 1);
    vTaskDelay(pdMS_TO_TICKS(cameraPulseWidth));
    gpio_set_level(CAMERA_OUTPUT, 0);
    ESP_LOGI(TAG, "Release trigger camera");
  }
}

void shootingSetup()
{
  shot::begin(VALVE_OUTPUT, FLASH_OUTPUT);
  xTaskCreate(countdownTask, "countdown", TASK_STACK_SIZE, nullptr, 5, &countdownTaskHandle);
  xTaskCreate(cameraTask, "camera", TASK_STACK_SIZE, nullptr, 5, &cameraTaskHandle);
}

void startCountdown()
{
  xTaskNotify(countdownTaskHandle, 0, eSetValueWithOverwrite);
}
