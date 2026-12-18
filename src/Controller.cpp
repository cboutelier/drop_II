#include "Controller.h"

#include <Arduino.h>
#include <StateMachine.h>

#include "Config.h"
#include "Inputs.h"
#include "Screens.h"
#include "Settings.h"
#include "Shooting.h"
#include "Sweep.h"

static const char *TAG = "drop";

static StateMachine machine = StateMachine();

// Time reference of the timed states (Initial, Wait), used by loop() only.
static unsigned long startTime;

//-------------------------------------------------- DIAGNOSTICS -----------------------------

// Smallest stack space left so far on each task (debug level only).
static void logStackMargins()
{
#if CORE_DEBUG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
  const TaskHandle_t tasks[] = {encoderTaskHandle, launchButtonTaskHandle, countdownTaskHandle, cameraTaskHandle, NULL};
  for (TaskHandle_t task : tasks)
  {
    ESP_LOGD(TAG, "Stack margin %s: %u bytes", pcTaskGetName(task), (unsigned)uxTaskGetStackHighWaterMark(task));
  }
#endif
}

//-------------------------------------------------- BUTTON ACTIONS -----------------------------

// Long press on the configure page.
static void goToPurge()
{
  // Page change queued before the state machine can react, so that the help
  // text set by PurgeStateMethod lands on the purge page.
  nextion::sendCommand("page 3");
  sweepStopEditing();
  purgeRequested = true;
}

static void PurgePressed()
{
  ESP_LOGI(TAG, "purging");
  gpio_set_level(VALVE_OUTPUT, 1);
}

static void PurgeReleased()
{
  gpio_set_level(VALVE_OUTPUT, 0);
  ESP_LOGI(TAG, "StopPurging");
}

static void DropOnceOnPurge()
{
  gpio_set_level(VALVE_OUTPUT, 1);
  vTaskDelay(pdMS_TO_TICKS(dropSize));
  gpio_set_level(VALVE_OUTPUT, 0);
}

// Every state sets the three actions of the launch button, so that none is
// left over from a previous state (NULL: nothing happens). The double click
// (sweep) stays attached: it only acts on the configure page.
static void setButtonActions(callbackFunction click, callbackFunction longPressStart, callbackFunction longPressStop)
{
  launchButton.attachClick(click);
  launchButton.attachLongPressStart(longPressStart);
  launchButton.attachLongPressStop(longPressStop);
}

//-------------------------------------------------- STATES -----------------------------

static void InitialStateMethod()
{
  if (machine.executeOnce)
  {
    startTime = millis();
    ESP_LOGI(TAG, "Initial state");
    setButtonActions(NULL, NULL, NULL);
  }
}

static void ConfigureStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "ConfigureStateMethod");
    startTime = millis();
    setButtonActions(buttonClick, NULL, goToPurge);
  }
}

static void ReadyStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "ReadyStateMethod");
    setButtonActions(buttonClick, NULL, NULL);
  }
}

static void LaunchStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "LaunchStateMethod");
    // Presses during the countdown and the wait are ignored, instead of
    // queueing a new shot.
    setButtonActions(NULL, NULL, NULL);
    startTime = millis();
    startCountdown();
  }
}

static void WaitStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "WaitStateMethod");
    logStackMargins();
  }
}

static void PurgeStateMethod()
{
  if (machine.executeOnce)
  {
    purgeRequested = false;
    currentPage = PURGE_PAGE;
    helpText.setText(HELP_PURGE);
    ESP_LOGI(TAG, "PurgeStateMethod");
    setButtonActions(DropOnceOnPurge, PurgePressed, PurgeReleased);
  }
}

static void PresetsStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "PresetsStateMethod");
    setButtonActions(NULL, NULL, NULL);
  }
}

//-------------------------------------------------- TRANSITIONS -----------------------------

static bool transitionInitialToConfigure()
{
  if (millis() > startTime + 3000)
  {
    showConfigurePage();
    return true;
  }
  return false;
}

static bool transitionConfigureToReady()
{
  if (launchPressed.exchange(false))
  {
    sweepStopEditing();
    saveSettings();
    nextion::sendCommand("page 2");
    runningCountDownField.setValue(countDownValue);
    currentPage = COUNTDOWN_PAGE;
    return true;
  }
  return false;
}

static bool transitionConfigureToPurge()
{
  if (purgeRequested.exchange(false))
  {
    ESP_LOGI(TAG, "Transition configure to purge");
    encoderChanged = false;
    return true;
  }
  return false;
}

static bool transitionConfigureToPresets()
{
  if (presetsRequested.exchange(false))
  {
    sweepStopEditing();
    presetsClosed = false;
    loadedPreset = -1;
    showPresetsPage();
    encoderChanged = false;
    return true;
  }
  return false;
}

static bool transitionPresetsToConfigure()
{
  // Back button, preset loaded, or encoder turned.
  bool closed = presetsClosed.exchange(false);
  if (!closed && !encoderChanged.exchange(false))
  {
    return false;
  }
  showConfigurePage();
  int slot = loadedPreset.exchange(-1);
  if (slot >= 0)
  {
    char text[48];
    snprintf(text, sizeof(text), "Prereglage %d charge.", slot + 1);
    helpText.setText(text);
  }
  return true;
}

static bool transitionPurgeToConfigure()
{
  if (encoderChanged.exchange(false))
  {
    ESP_LOGI(TAG, "Quitting purge...");
    // Encoder turned while the valve is held open: it must not stay open.
    gpio_set_level(VALVE_OUTPUT, 0);
    purgeRequested = false;
    showConfigurePage();
    return true;
  }
  return false;
}

static bool transitionReadyToConfigure()
{
  if (encoderChanged.exchange(false))
  {
    showConfigurePage();
    return true;
  }
  return false;
}

static bool transitionReadyToLaunch()
{
  return launchPressed.exchange(false);
}

static bool transitionLaunchToWait()
{
  if (countDownValue == 0)
  {
    startTime = millis();
    return true;
  }
  return false;
}

static bool transitionWaitToReady()
{
  if (millis() > startTime + 5000)
  {
    // 5 s after the countdown: the sequence is over, its settings were read.
    sweepAfterShot();
    runningCountDownField.setValue(countDownStart);
    countDownValue = countDownStart.load();
    return true;
  }
  return false;
}

//-------------------------------------------------- PUBLIC -----------------------------

void controllerSetup()
{
  State *InitialState = machine.addState(&InitialStateMethod);
  State *ConfigureState = machine.addState(&ConfigureStateMethod);
  State *ReadyState = machine.addState(&ReadyStateMethod);
  State *LaunchState = machine.addState(&LaunchStateMethod);
  State *WaitState = machine.addState(&WaitStateMethod);
  State *PurgeState = machine.addState(&PurgeStateMethod);
  State *PresetsState = machine.addState(&PresetsStateMethod);

  InitialState->addTransition(&transitionInitialToConfigure, ConfigureState);
  ConfigureState->addTransition(&transitionConfigureToReady, ReadyState);
  ConfigureState->addTransition(&transitionConfigureToPurge, PurgeState);
  ConfigureState->addTransition(&transitionConfigureToPresets, PresetsState);
  PurgeState->addTransition(&transitionPurgeToConfigure, ConfigureState);
  PresetsState->addTransition(&transitionPresetsToConfigure, ConfigureState);
  ReadyState->addTransition(&transitionReadyToConfigure, ConfigureState);
  ReadyState->addTransition(&transitionReadyToLaunch, LaunchState);
  LaunchState->addTransition(&transitionLaunchToWait, WaitState);
  WaitState->addTransition(&transitionWaitToReady, ReadyState);
}

void controllerRun()
{
  machine.run();
}
