#pragma once

#include <Arduino.h>
#include <driver/gpio.h>

// Precise drop and flash sequence.
//
// The whole sequence is computed upfront as a list of GPIO changes, each with
// its time in microseconds from the start. A one-shot esp_timer plays it: each
// callback wakes up a little before the next change, then busy-waits until the
// exact microsecond. Precision is a few microseconds (interrupt latency),
// instead of the 1 ms ticks and task scheduling of vTaskDelay.
//
// Timeline (same as the former drop/flash tasks):
//   drop i opens at i * (dropSize + interval) and stays open dropSize;
//   the flash fires flashDelay after the end of the FIRST drop.
namespace shot
{
  constexpr uint32_t MAX_DROPS = 30;

  struct Settings
  {
    uint32_t dropSizeMs;   // valve opening time of each drop
    uint32_t intervalMs;   // valve closed between two drops
    uint32_t dropCount;    // number of drops
    uint32_t flashDelayMs; // from the end of the first drop to the flash
    uint32_t flashPulseMs; // flash trigger pulse, 0 for no flash (purge)
  };

  // Creates the timer. The pins must already be configured as outputs.
  void begin(gpio_num_t valvePin, gpio_num_t flashPin);

  // Starts a sequence about 1 ms from now. Returns false if a sequence is
  // still running, or if begin() was not called.
  bool start(const Settings &settings);

  bool isRunning();

  // Aborts the running sequence, if any, and leaves the valve and the flash
  // off. Waits about 2 ms: call it from a task, not from an interrupt.
  void stop();
}
