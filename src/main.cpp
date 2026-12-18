#include <Arduino.h>
#include <ESPRotary.h>
#include <OneButton.h>
#include <StateMachine.h>
#include <Preferences.h>
#include <DFRobotDFPlayerMini.h>
#include <algorithm>
#include <atomic>

#include "NextionDisplay.h"
#include "ShotSequencer.h"

// Console logs: level set by CORE_DEBUG_LEVEL in platformio.ini (3 = info,
// 4 = debug, including the Nextion exchanges and the stack margins).
static const char *TAG = "drop";

//-------------------------------------------------- PINS -----------------------------

#define VALVE_OUTPUT GPIO_NUM_5
#define FLASH_OUTPUT GPIO_NUM_18
#define CAMERA_OUTPUT GPIO_NUM_19

// Rotary encoder. GPIO35 is input-only, without internal pull-up: the encoder
// module must provide it (the "input-only pad has no internal PU" error at
// boot is harmless then). The encoder push button (GPIO34) is not used.
#define ROTARY_ENCODER_CLK_PIN 32 // called A in library
#define ROTARY_ENCODER_DT_PIN 35  // called B in library
#define CLICKS_PER_STEP 4

#define LAUNCH_BUTTON_PIN 33

// DFPlayer on Serial1, Nextion on Serial2 (default pins GPIO16/17).
#define DFPLAYER_RX_PIN GPIO_NUM_23
#define DFPLAYER_TX_PIN GPIO_NUM_22

//-------------------------------------------------- SHARED STATE -----------------------------

// Variables shared between tasks running on both cores (encoder, launch
// button, countdown, camera, loop) are atomic: each read or write is seen
// whole and up to date by the other tasks.

// Settings: written by the encoder task, read by the countdown task.
std::atomic<int> delayFirstDrop{456}; // ms from the end of the first drop to the flash
std::atomic<int> countDownStart{5};   // s
std::atomic<int> countDownValue{0};   // s, remaining
std::atomic<int> dropSize{30};        // ms the valve stays open
std::atomic<int> dropCount{1};
std::atomic<int> interval{120};       // ms between two drops

std::atomic<int> selectedField{1};

// Events raised by the encoder and button tasks, consumed by the state
// machine in loop() with exchange(false), so that none can be lost.
std::atomic<bool> launchPressed{false};
std::atomic<bool> encoderChanged{false};
std::atomic<bool> purgeRequested{false};
std::atomic<int> currentPage{0};

const int cameraPulseWidth = 2500; // ms
const int flashPulseWidth = 10;    // ms

// Lower bounds of the settings, and no upper bound (except the drop count).
const int SETTING_MAX = 99999;
const int MIN_DROP_SIZE = 20;

// Time reference of the timed states (Initial, Wait), used by loop() only.
unsigned long startTime;

//-------------------------------------------------- NEXTION -----------------------------

// Pages
#define CONFIGURE_PAGE 1
#define COUNTDOWN_PAGE 2
#define PURGE_PAGE 3

// Component ids of the fields on the "configure" page
#define DELAY_FIELD 2
#define INTERVAL_FIELD 3
#define DROPCOUNT_FIELD 4
#define DROPSIZE_FIELD 5
#define COUNTDOWN_FIELD 6

const nextion::Number delayFirstDropField("delay_ms");
const nextion::Number countDownField("countdown");
const nextion::Number dropSizeField("drop_size");
const nextion::Number dropCountField("drops_count");
const nextion::Number intervalField("interval");

// Page "countdown"
const nextion::Number runningCountDownField("coundown_v");

// Text area (id 7) of the "configure" and "purge" pages: 2 lines of about
// 50 characters. No accents: the font may not have them.
const nextion::Text helpText("help");
const char *const HELP_NO_FIELD = "Touchez un champ pour le regler avec l'encodeur.";
const char *const HELP_PURGE = "Appui long : vanne ouverte. Appui court : une goutte. Tourner l'encodeur : retour.";

// A field is highlighted by cropping its background from another picture
// (picc): 0 is the plain dashboard, each field has its "selected" variant.
struct Field
{
  int id;
  const char *name;
  int selectedPicture;
  const char *help;
};

const Field FIELDS[] = {
    {DELAY_FIELD, "delay_ms", 1, "Temps entre la fin de la 1re goutte et le flash. Plus long : la scene est saisie plus tard."},
    {COUNTDOWN_FIELD, "countdown", 2, "Secondes avant le tir. L'appareil s'ouvre 1 s avant la premiere goutte."},
    {DROPCOUNT_FIELD, "drops_count", 3, "Gouttes lachees a chaque tir. 2 ou plus pour obtenir des collisions."},
    {DROPSIZE_FIELD, "drop_size", 4, "Temps d'ouverture de la vanne pour chaque goutte. Plus long : goutte plus grosse."},
    {INTERVAL_FIELD, "interval", 5, "Vanne fermee entre deux gouttes. Regle le moment, donc la hauteur, de la collision."},
};

const Field *findField(int id)
{
  for (const Field &field : FIELDS)
  {
    if (field.id == id)
    {
      return &field;
    }
  }
  return nullptr;
}

//-------------------------------------------------- AUDIO -----------------------------

#define FPSerial Serial1
DFRobotDFPlayerMini myDFPlayer;
// Each attempt resets the player and waits up to about 2.2 s for its answer.
#define DFPLAYER_ATTEMPTS 3
// Set in setup() before the other tasks start, then only read.
bool audioAvailable = false;

//-------------------------------------------------- TASKS -----------------------------

// Stack sizes are in bytes on ESP32. Build with CORE_DEBUG_LEVEL=4 to log the
// margin left on each of them after every shot.
#define TASK_STACK_SIZE 4096

StateMachine machine = StateMachine();
Preferences preferences;
ESPRotary encoder;
OneButton launchButton;

TaskHandle_t encoderTaskHandle;
TaskHandle_t launchButtonTaskHandle;
TaskHandle_t countdownTaskHandle;
TaskHandle_t cameraTaskHandle;

void defineStateMachine();
void loadSettings();
void saveSettings();
void initConfigurePage();
void selectField(int previousSelected, int selected);
void onDisplayTouch(uint8_t page, uint8_t component, bool pressed);
void countdownTask(void *);
void cameraTask(void *);

//-------------------------------------------------- ENCODER -----------------------------

// Adds delta to a setting, kept within [minValue, maxValue], and shows it.
void adjustSetting(std::atomic<int> &setting, int delta, int minValue, int maxValue, const nextion::Number &field)
{
  int value = std::min(maxValue, std::max(minValue, setting.load() + delta));
  setting = value;
  field.setValue(value);
}

void onEncoderChanged(ESPRotary &r)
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
    adjustSetting(interval, delta, 1, SETTING_MAX, intervalField);
    break;
  default:
    break;
  }
}

void encoderTask(void *)
{
  ESP_LOGD(TAG, "%s running on core %d", pcTaskGetName(NULL), xPortGetCoreID());
  for (;;)
  {
    // ESPRotary polls the pins: poll often enough not to miss steps.
    encoder.loop();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}

void encoderSetup()
{
  encoder.begin(ROTARY_ENCODER_DT_PIN, ROTARY_ENCODER_CLK_PIN, CLICKS_PER_STEP);
  encoder.setChangedHandler(onEncoderChanged);
  // Turning fast moves the millisecond settings by 5 per click.
  encoder.enableSpeedup(true);

  xTaskCreatePinnedToCore(encoderTask, "encoder", TASK_STACK_SIZE, NULL, 2, &encoderTaskHandle, 0);
}

//-------------------------------------------------- LAUNCH BUTTON -----------------------------

void launchButtonTask(void *)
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

void buttonSetup()
{
  launchButton.setup(LAUNCH_BUTTON_PIN, INPUT_PULLUP, true);
  launchButton.attachClick(buttonClick);

  xTaskCreatePinnedToCore(launchButtonTask, "launch_button", TASK_STACK_SIZE, NULL, 2, &launchButtonTaskHandle, 1);
}

//-------------------------------------------------- SETUP -----------------------------

void configureGPIO()
{
  gpio_config_t io_conf = {};
  io_conf.intr_type = GPIO_INTR_DISABLE;
  io_conf.mode = GPIO_MODE_OUTPUT;
  io_conf.pin_bit_mask = (1ULL << VALVE_OUTPUT) | (1ULL << FLASH_OUTPUT) | (1ULL << CAMERA_OUTPUT);
  // Pull-downs keep the outputs low while the ESP32 boots.
  io_conf.pull_down_en = GPIO_PULLDOWN_ENABLE;
  io_conf.pull_up_en = GPIO_PULLUP_DISABLE;
  gpio_config(&io_conf);
}

void setupAudio()
{
  FPSerial.begin(9600, SERIAL_8N1, DFPLAYER_RX_PIN, DFPLAYER_TX_PIN);
  ESP_LOGI(TAG, "Initializing DFPlayer");

  // Retried: when everything powers up together, the player may still be
  // starting (reading the SD card) at the first attempt.
  for (int attempt = 1; attempt <= DFPLAYER_ATTEMPTS && !audioAvailable; attempt++)
  {
    audioAvailable = myDFPlayer.begin(FPSerial, /*isACK = */ true, /*doReset = */ true);
    if (!audioAvailable)
    {
      ESP_LOGW(TAG, "DFPlayer not responding (attempt %d/%d)", attempt, DFPLAYER_ATTEMPTS);
    }
  }

  if (audioAvailable)
  {
    ESP_LOGI(TAG, "DFPlayer online");
    myDFPlayer.volume(10); // 0 to 30
    myDFPlayer.play(1);
  }
  else
  {
    // Not fatal: shooting works without the spoken countdown.
    Serial.println(F("DFPlayer unavailable (check its wiring and SD card): no spoken countdown."));
  }
}

void setup()
{
  Serial.begin(9600);
  delay(1000);
  configureGPIO();
  shot::begin(VALVE_OUTPUT, FLASH_OUTPUT);

  setupAudio();
  loadSettings();

  nextion::begin(Serial2, 9600);
  nextion::sendCommand("thsp=600"); // sleep after 10 minutes without touch
  nextion::sendCommand("thup=1");   // wake up on touch

  encoderSetup();
  buttonSetup();
  defineStateMachine();
  nextion::onTouch(onDisplayTouch);

  xTaskCreate(countdownTask, "countdown", TASK_STACK_SIZE, nullptr, 5, &countdownTaskHandle);
  xTaskCreate(cameraTask, "camera", TASK_STACK_SIZE, nullptr, 5, &cameraTaskHandle);
}

void loop()
{
  nextion::processEvents();
  machine.run();
}

//-------------------------------------------------- CONFIGURE PAGE -----------------------------

void selectField(int previousSelected, int selected)
{
  char command[32];
  const Field *previous = findField(previousSelected);
  if (previous != nullptr)
  {
    snprintf(command, sizeof(command), "%s.picc=0", previous->name);
    nextion::sendCommand(command);
  }
  const Field *next = findField(selected);
  if (next != nullptr)
  {
    snprintf(command, sizeof(command), "%s.picc=%d", next->name, next->selectedPicture);
    nextion::sendCommand(command);
  }
  helpText.setText(next != nullptr ? next->help : HELP_NO_FIELD);
  ESP_LOGD(TAG, "Selected: %d", selected);
  selectedField = selected;
}

void initConfigurePage()
{
  delayFirstDropField.setValue(delayFirstDrop);
  countDownField.setValue(countDownStart);
  dropSizeField.setValue(dropSize);
  dropCountField.setValue(dropCount);
  intervalField.setValue(interval);
}

void showConfigurePage()
{
  nextion::sendCommand("page 1");
  initConfigurePage();
  // Loading the page resets the highlight: show the selection and its help again.
  selectField(0, selectedField);
  currentPage = CONFIGURE_PAGE;
}

// Called from loop(), through nextion::processEvents().
void onDisplayTouch(uint8_t page, uint8_t component, bool pressed)
{
  // React on release, on the configure page only.
  if (pressed || page != CONFIGURE_PAGE || findField(component) == nullptr)
  {
    return;
  }
  ESP_LOGD(TAG, "Selection %d -> %d", selectedField.load(), component);
  selectField(selectedField, component);
}

//-------------------------------------------------- DIAGNOSTICS -----------------------------

// Smallest stack space left so far on each task (debug level only).
void logStackMargins()
{
#if CORE_DEBUG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
  const TaskHandle_t tasks[] = {encoderTaskHandle, launchButtonTaskHandle, countdownTaskHandle, cameraTaskHandle, NULL};
  for (TaskHandle_t task : tasks)
  {
    ESP_LOGD(TAG, "Stack margin %s: %u bytes", pcTaskGetName(task), (unsigned)uxTaskGetStackHighWaterMark(task));
  }
#endif
}

//-------------------------------------------------- STATE MACHINE -----------------------------

void goToPurge()
{
  // Page change queued before the state machine can react, so that the help
  // text set by PurgeStateMethod lands on the purge page.
  nextion::sendCommand("page 3");
  purgeRequested = true;
}

void ConfigureStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "ConfigureStateMethod");
    startTime = millis();
    launchButton.attachClick(buttonClick);
    launchButton.attachLongPressStop(goToPurge);
  }
}

void ReadyStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "ReadyStateMethod");
  }
}

void LaunchStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "LaunchStateMethod");
    startTime = millis();
    xTaskNotify(countdownTaskHandle, 0, eSetValueWithOverwrite);
  }
}

void WaitStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "WaitStateMethod");
    logStackMargins();
  }
}

void PurgePressed()
{
  ESP_LOGI(TAG, "purging");
  gpio_set_level(VALVE_OUTPUT, 1);
}

void PurgeReleased()
{
  gpio_set_level(VALVE_OUTPUT, 0);
  ESP_LOGI(TAG, "StopPurging");
}

void DropOnceOnPurge()
{
  gpio_set_level(VALVE_OUTPUT, 1);
  vTaskDelay(pdMS_TO_TICKS(dropSize));
  gpio_set_level(VALVE_OUTPUT, 0);
}

void PurgeStateMethod()
{
  if (machine.executeOnce)
  {
    purgeRequested = false;
    currentPage = PURGE_PAGE;
    helpText.setText(HELP_PURGE);
    ESP_LOGI(TAG, "PurgeStateMethod");
    launchButton.attachLongPressStop(PurgeReleased);
    launchButton.attachLongPressStart(PurgePressed);
    launchButton.attachClick(DropOnceOnPurge);
  }
}

bool transitionInitialToConfigure()
{
  if (millis() > startTime + 3000)
  {
    showConfigurePage();
    return true;
  }
  return false;
}

bool transitionConfigureToReady()
{
  if (launchPressed.exchange(false))
  {
    saveSettings();
    nextion::sendCommand("page 2");
    runningCountDownField.setValue(countDownValue);
    currentPage = COUNTDOWN_PAGE;
    return true;
  }
  return false;
}

bool transitionConfigureToPurge()
{
  if (purgeRequested.exchange(false))
  {
    ESP_LOGI(TAG, "Transition configure to purge");
    encoderChanged = false;
    return true;
  }
  return false;
}

bool transitionPurgeToConfigure()
{
  if (encoderChanged.exchange(false))
  {
    ESP_LOGI(TAG, "Quitting purge...");
    purgeRequested = false;
    showConfigurePage();
    return true;
  }
  return false;
}

bool transitionReadyToConfigure()
{
  if (encoderChanged.exchange(false))
  {
    showConfigurePage();
    return true;
  }
  return false;
}

bool transitionReadyToLaunch()
{
  return launchPressed.exchange(false);
}

bool transitionLaunchToWait()
{
  if (countDownValue == 0)
  {
    startTime = millis();
    return true;
  }
  return false;
}

bool transitionWaitToReady()
{
  if (millis() > startTime + 5000)
  {
    runningCountDownField.setValue(countDownStart);
    countDownValue = countDownStart.load();
    return true;
  }
  return false;
}

void defineStateMachine()
{
  State *InitialState = machine.addState([]()
                                         {
    if (machine.executeOnce)
    {
      startTime = millis();
      ESP_LOGI(TAG, "Initial state");
    } });

  State *ConfigureState = machine.addState(&ConfigureStateMethod);
  State *ReadyState = machine.addState(&ReadyStateMethod);
  State *LaunchState = machine.addState(&LaunchStateMethod);
  State *WaitState = machine.addState(&WaitStateMethod);
  State *PurgeState = machine.addState(&PurgeStateMethod);

  InitialState->addTransition(&transitionInitialToConfigure, ConfigureState);
  ConfigureState->addTransition(&transitionConfigureToReady, ReadyState);
  ConfigureState->addTransition(&transitionConfigureToPurge, PurgeState);
  PurgeState->addTransition(&transitionPurgeToConfigure, ConfigureState);
  ReadyState->addTransition(&transitionReadyToConfigure, ConfigureState);
  ReadyState->addTransition(&transitionReadyToLaunch, LaunchState);
  LaunchState->addTransition(&transitionLaunchToWait, WaitState);
  WaitState->addTransition(&transitionWaitToReady, ReadyState);
}

//-------------------------------------------------- SETTINGS -----------------------------

// Keys in the "drop" preferences namespace
#define DELAY_FIRST_DROP_MS "FIRST_DR_MS"
#define COUNT_DOWN "COUNT_DOWN"
#define DROP_SIZE_MS "DR_SIZE_MS"
#define DROP_INTERVAL_MS "DR_INT_MS"
#define DROP_COUNT "DROP_COUNT"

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

//-------------------------------------------------- SHOOTING -----------------------------

void countdownTask(void *)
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
      if (audioAvailable)
      {
        myDFPlayer.play(remaining + 1);
      }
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

void cameraTask(void *)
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
