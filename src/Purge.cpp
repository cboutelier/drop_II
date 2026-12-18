#include "Purge.h"

#include <Arduino.h>

#include "Config.h"
#include "NextionDisplay.h"
#include "Settings.h"
#include "ShotSequencer.h"

static const char *TAG = "drop";

static const unsigned long MAX_DRAIN_MS = 10UL * 60 * 1000;
static const uint32_t PRIME_PULSE_MS = 50;
static const uint32_t PRIME_PULSES = 20;
static const unsigned long PRIME_PAUSE_MS = 1000;
static const uint32_t PRIME_TEST_DROPS = 3;

enum Request : uint8_t
{
  CLICK,
  DOUBLE_CLICK,
  MULTI_CLICK,
  LONG_PRESS_START,
  LONG_PRESS_STOP,
};

enum Mode
{
  IDLE,
  HELD,        // long press
  DRAIN,       // double click
  PRIME_BURST, // triple click: pulses
  PRIME_PAUSE,
  PRIME_DROPS, // triple click: test drops
};

static QueueHandle_t requests;

// Used by loop() only (purgeRun, purgeStop).
static Mode mode = IDLE;
static unsigned long modeStart;

// Page title: the purge page has no help area, its title shows the mode.
static void showTitle(const char *title)
{
  nextion::setText("t0", title);
}

static void setMode(Mode next)
{
  mode = next;
  modeStart = millis();
}

static void stopAll()
{
  shot::stop();
  gpio_set_level(VALVE_OUTPUT, 0);
  if (mode != IDLE)
  {
    ESP_LOGI(TAG, "Purge: stopped");
    showTitle("PURGE");
  }
  setMode(IDLE);
}

static void startSequence(uint32_t openMs, uint32_t closedMs, uint32_t count)
{
  // flashPulseMs 0: no flash.
  shot::start({openMs, closedMs, count, 0, 0});
}

static void queueRequest(Request request)
{
  xQueueSend(requests, &request, 0);
}

void purgeClick() { queueRequest(CLICK); }
void purgeDoubleClick() { queueRequest(DOUBLE_CLICK); }
void purgeMultiClick() { queueRequest(MULTI_CLICK); }
void purgeLongPressStart() { queueRequest(LONG_PRESS_START); }
void purgeLongPressStop() { queueRequest(LONG_PRESS_STOP); }

void purgeSetup()
{
  requests = xQueueCreate(4, sizeof(Request));
}

static void handleRequest(Request request)
{
  bool busy = mode == DRAIN || mode == PRIME_BURST || mode == PRIME_PAUSE || mode == PRIME_DROPS;
  switch (request)
  {
  case CLICK:
    if (busy)
    {
      stopAll();
    }
    else if (!shot::isRunning())
    {
      startSequence(dropSize, 0, 1);
    }
    break;
  case DOUBLE_CLICK:
    stopAll();
    if (!busy)
    {
      gpio_set_level(VALVE_OUTPUT, 1);
      setMode(DRAIN);
      showTitle("VIDANGE");
      ESP_LOGI(TAG, "Purge: drain");
    }
    break;
  case MULTI_CLICK:
    stopAll();
    if (!busy)
    {
      startSequence(PRIME_PULSE_MS, PRIME_PULSE_MS, PRIME_PULSES);
      setMode(PRIME_BURST);
      showTitle("AMORCAGE");
      ESP_LOGI(TAG, "Purge: prime");
    }
    break;
  case LONG_PRESS_START:
    stopAll();
    gpio_set_level(VALVE_OUTPUT, 1);
    setMode(HELD);
    break;
  case LONG_PRESS_STOP:
    if (mode == HELD)
    {
      gpio_set_level(VALVE_OUTPUT, 0);
      setMode(IDLE);
    }
    break;
  }
}

void purgeRun()
{
  Request request;
  while (xQueueReceive(requests, &request, 0) == pdTRUE)
  {
    handleRequest(request);
  }

  switch (mode)
  {
  case DRAIN:
    if (millis() - modeStart >= MAX_DRAIN_MS)
    {
      ESP_LOGI(TAG, "Purge: drain timeout");
      stopAll();
    }
    break;
  case PRIME_BURST:
    if (!shot::isRunning())
    {
      setMode(PRIME_PAUSE);
    }
    break;
  case PRIME_PAUSE:
    if (millis() - modeStart >= PRIME_PAUSE_MS)
    {
      startSequence(dropSize, interval, PRIME_TEST_DROPS);
      setMode(PRIME_DROPS);
    }
    break;
  case PRIME_DROPS:
    if (!shot::isRunning())
    {
      ESP_LOGI(TAG, "Purge: primed");
      stopAll();
    }
    break;
  default:
    break;
  }
}

void purgeStop()
{
  // Requests queued just before leaving the page are dropped.
  xQueueReset(requests);
  stopAll();
}
