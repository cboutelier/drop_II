#include "ShotSequencer.h"

#include <algorithm>
#include <atomic>
#include <esp_timer.h>

namespace shot
{
  namespace
  {
    constexpr const char *TAG = "shot";

    constexpr size_t MAX_EVENTS = 2 * MAX_DROPS + 2;

    // Wake up this long before an event, then busy-wait to the exact time.
    // Covers the esp_timer dispatch latency (tens of microseconds).
    constexpr int64_t EARLY_US = 300;
    // Delay between start() and the first event.
    constexpr int64_t START_DELAY_US = 1000;

    struct Event
    {
      int64_t atUs; // from the start of the sequence
      gpio_num_t pin;
      uint32_t level;
    };

    gpio_num_t valve;
    gpio_num_t flash;
    esp_timer_handle_t timer = nullptr;

    // Written by start() before the timer is armed, then only read and
    // advanced by the timer callback.
    Event events[MAX_EVENTS];
    size_t eventCount = 0;
    size_t nextEvent = 0;
    int64_t startUs = 0;

    std::atomic<bool> running{false};
    std::atomic<bool> aborted{false};

    void addEvent(int64_t atUs, gpio_num_t pin, uint32_t level)
    {
      events[eventCount++] = {atUs, pin, level};
    }

    // Runs in the esp_timer task (priority 22): nothing in the project
    // preempts it, except interrupts.
    void onTimer(void *)
    {
      while (nextEvent < eventCount && !aborted)
      {
        const Event &event = events[nextEvent];
        const int64_t dueUs = startUs + event.atUs;
        const int64_t remainingUs = dueUs - esp_timer_get_time();
        if (remainingUs > EARLY_US)
        {
          esp_timer_start_once(timer, remainingUs - EARLY_US);
          return;
        }
        while (esp_timer_get_time() < dueUs)
        {
          // busy-wait, at most EARLY_US
        }
        if (aborted)
        {
          break;
        }
        gpio_set_level(event.pin, event.level);
        nextEvent++;
      }
      running = false;
    }
  }

  void begin(gpio_num_t valvePin, gpio_num_t flashPin)
  {
    valve = valvePin;
    flash = flashPin;

    esp_timer_create_args_t args = {};
    args.callback = &onTimer;
    args.dispatch_method = ESP_TIMER_TASK;
    args.name = "shot";
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
  }

  bool start(const Settings &settings)
  {
    if (timer == nullptr)
    {
      ESP_LOGE(TAG, "start() called before begin()");
      return false;
    }
    bool expected = false;
    if (!running.compare_exchange_strong(expected, true))
    {
      ESP_LOGW(TAG, "Sequence already running, launch ignored");
      return false;
    }

    uint32_t drops = settings.dropCount;
    if (drops > MAX_DROPS)
    {
      ESP_LOGW(TAG, "%u drops requested, limited to %u", drops, MAX_DROPS);
      drops = MAX_DROPS;
    }

    const int64_t dropUs = int64_t(settings.dropSizeMs) * 1000;
    const int64_t periodUs = dropUs + int64_t(settings.intervalMs) * 1000;
    const int64_t flashUs = dropUs + int64_t(settings.flashDelayMs) * 1000;

    eventCount = 0;
    nextEvent = 0;
    for (uint32_t i = 0; i < drops; i++)
    {
      addEvent(i * periodUs, valve, 1);
      addEvent(i * periodUs + dropUs, valve, 0);
    }
    if (settings.flashPulseMs > 0)
    {
      addEvent(flashUs, flash, 1);
      addEvent(flashUs + int64_t(settings.flashPulseMs) * 1000, flash, 0);
    }

    // Stable: at equal times, the order above is kept.
    std::stable_sort(events, events + eventCount,
                     [](const Event &a, const Event &b)
                     { return a.atUs < b.atUs; });

    // Logged before arming the timer: no console output during the sequence.
    if (settings.flashPulseMs > 0)
    {
      ESP_LOGI(TAG, "%u drop(s) of %u ms every %u ms, flash %u ms after the first one",
               drops, settings.dropSizeMs, settings.dropSizeMs + settings.intervalMs, settings.flashDelayMs);
    }
    else
    {
      ESP_LOGI(TAG, "%u drop(s) of %u ms every %u ms, no flash",
               drops, settings.dropSizeMs, settings.dropSizeMs + settings.intervalMs);
    }

    startUs = esp_timer_get_time() + START_DELAY_US;
    esp_timer_start_once(timer, START_DELAY_US - EARLY_US);
    return true;
  }

  bool isRunning()
  {
    return running;
  }

  void stop()
  {
    if (timer == nullptr || !running)
    {
      return;
    }
    aborted = true;
    esp_timer_stop(timer);
    // A callback already running sees the flag before its next GPIO change;
    // its busy-wait lasts at most EARLY_US. Wait for it, then force the
    // outputs off.
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level(valve, 0);
    gpio_set_level(flash, 0);
    running = false;
    aborted = false;
    ESP_LOGI(TAG, "Sequence stopped");
  }
}
