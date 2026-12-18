#include <Arduino.h>
#include "NextionDisplay.h"
#include <ESPRotary.h>
#include "OneButton.h"
#include <StateMachine.h>
#include <Preferences.h>
#include "DFRobotDFPlayerMini.h"
#include <atomic>

// Console logs: level set by CORE_DEBUG_LEVEL in platformio.ini (3 = info,
// 4 = debug, including the Nextion exchanges).
static const char *TAG = "drop";

StateMachine machine = StateMachine();
extern std::atomic<bool> launchPressed;
extern std::atomic<bool> encoderChanged;
extern std::atomic<bool> purgeRequested;
extern std::atomic<int> currentPage;

#define DELAY_FIRST_DROP_MS "FIRST_DR_MS"
#define COUNT_DOWN "COUNT_DOWN"
#define DROP_SIZE_MS "DR_SIZE_MS"
#define DROP_INTERVAL_MS "DR_INT_MS"
#define DROP_COUNT "DROP_COUNT"

#define VALVE_OUTPUT GPIO_NUM_5
#define FLASH_OUTPUT GPIO_NUM_18
#define CAMERA_OUTPUT GPIO_NUM_19

//-------------------------------------------------- ENCODER REGION -----------------------------

// Define Rotary Encoder pins
#define ROTARY_ENCODER_CLK_PIN 32 // called A in library
#define ROTARY_ENCODER_DT_PIN 35  // called B in library
#define ROTARY_ENCODER_BUTTON_PIN 34
#define CLICKS_PER_STEP 4
#define LAUNCH_BUTTON_PIN 33

void encoderSetup();
void rotate(ESPRotary &r);
void showDirection(ESPRotary &r);
void buttonSetup();
void defineStateMachine();
void loadSettings();
void saveSettings();

// Structure to hold time/data pairs
struct Data_t
{
  float stime = 0;
  float wt = 0;
} RX_Data_t;

// Structure to monitor rotary encoder status
struct Encoder_s
{
  int8_t rotar_state;     // = 0;   //not currently used.will show -255 to +255.
  int8_t rotar_direction; // = 0; //only used for testing.
  int8_t btn_click;       //= 0;      //0 for no btn click; 1 for btn click
  int8_t process_state;   // = 0; //with rotor state controls opertions; see onButtonClick
} Encoder_state;

// smple way to set struct to defaults...
Encoder_s defaults = {0, 0, 0, 0};
Encoder_s params = defaults; // then use parans = defaults as needd to reset individually

ESPRotary r;
int taskCore;

// Task handle dedicated to the encoder
TaskHandle_t Encoder_Handle;

void EncoderTask(void *pvParameters)
{
  ESP_LOGD(TAG, "%s running on core %d", pcTaskGetName(NULL), xPortGetCoreID());
  while (true)
  {
    // these two ESPEncoder library fcns use the callback fcns found after
    // loop() to make changes to the encoder struct. and drive the
    // other tasks
    r.loop(); // rotor handling [this loop() is defined in ESPRotary
    // b.loop(); //button handlin
    // Serial.println(Encoder_state.btn_click);
    vTaskDelay(20);
  }
}
//-------------------------------------------------- END ENCODER REGION -----------------------------

//-------------------------------------------------- LAUNCH BUTTON REGION -----------------------------
OneButton lauchButton;
TaskHandle_t LaunchButton_Handle;

void LaunchButtongTask(void *pvParameters)
{
  ESP_LOGD(TAG, "%s running on core %d", pcTaskGetName(NULL), xPortGetCoreID());
  while (true)
  {
    lauchButton.tick();
    vTaskDelay(10);
  }
}
void buttonClick()
{
  ESP_LOGI(TAG, "Button launch clicked...");
  launchPressed = true;
}

void buttonSetup()
{
  lauchButton.setup(LAUNCH_BUTTON_PIN, INPUT_PULLUP, true);
  lauchButton.attachClick(buttonClick);

  ESP_LOGD(TAG, "Setting up button task.");

  taskCore = 1; // use primary core ro monitor rotary encoder
  xTaskCreatePinnedToCore(
      LaunchButtongTask,    /* Function to implement the task */
      "LaunchButtonTask",   /* Name of the task */
      15000,                /* Stack size in words; not necessarily optimized*/
      NULL,                 /* Task input parameter */
      2,                    /* Priority of the task */
      &LaunchButton_Handle, /* Handle for start, stopping, resuming task*/
      taskCore);            /* Core where the task should run */
  ESP_LOGD(TAG, "Launch button task started.");
}

//-------------------------------------------------- END LAUNCH BUTTON REGION -----------------------------

//-------------------------------------------------- NEXTION REGION -----------------------------

#define BACKGROUND_ID 0
#define DELAY_SELECTED_ID 1
#define COUNT_DOWN_SELECTED_ID 2
#define DROP_SIZE_SELECTED_ID 4
#define DROP_COUNT_SELECTED_ID 3
#define INTERVAL_FIELD_SELECTED_ID 5
#define DELAY_FIELD 2
#define COUNTDOWN_FIELD 6
#define DROPSIZE_FIELD 5
#define DROPCOUNT_FIELD 4
#define INTERVAL_FIELD 3

// Page "configure" (id 1): the component ids are the *_FIELD values above.
#define CONFIGURE_PAGE 1
const nextion::Number delayFirstDropField("delay_ms");
const nextion::Number countDownField("countdown");
const nextion::Number dropSizeField("drop_size");
const nextion::Number dropCountField("drops_count");
const nextion::Number intervalField("interval");

// Page "countdown" (id 2)
const nextion::Number runningCountDownField("coundown_v");

void selectField(int previousSelected, int selected);
void onDisplayTouch(uint8_t page, uint8_t component, bool pressed);
void initMainPage();

//-------------------------------------------------- END NEXTION REGION -----------------------------

#define FPSerial Serial1
DFRobotDFPlayerMini myDFPlayer;

//-------------------------------------------------- BUSINESS REGION -----------------------------
Preferences preferences;

// Variables shared between tasks running on both cores (encoder, launch
// button, countdown, drop/flash/camera, loop) are atomic: each read or write
// is seen whole and up to date by the other tasks.

// Settings: written by the encoder task, read by the shooting tasks.
std::atomic<int> delayFirstDrop{456};
std::atomic<int> countDownStart{5};
std::atomic<int> countDownValue{0};
// Size of the drop in ms
std::atomic<int> dropSize{30};

// Number of drops to launch
std::atomic<int> dropCount{1};

// Interval between drops
std::atomic<int> interval{120};

std::atomic<int> selectedField{1};

// Events raised by the encoder and button tasks, consumed by the state
// machine in loop() with exchange(false), so that none can be lost.
std::atomic<bool> launchPressed{false};
std::atomic<bool> encoderChanged{false};
std::atomic<bool> purgeRequested{false};
std::atomic<int> currentPage{0};

const int cameraPulseWidth = 2500;
const int flashPulseWidth = 10;

unsigned long startTime;

// Define direct port access.
#define dwon(port, pin) (port |= _BV(pin))
#define dwoff(port, pin) (port &= ~(_BV(pin)))

static TaskHandle_t task_handle_countdown;
static TaskHandle_t task_drop_release;
static TaskHandle_t task_camera_fire;
static TaskHandle_t task_flash_fire;

// static void process_callback_queue(void *pvParameters);
static void process_countdown_queue(void *pvParameters);
static void process_release_drop_queue(void *pvParameters);
static void process_camera_fire_queue(void *pvParameters);
static void process_flash_fire_queue(void *pvParameters);

void configureGPIO()
{

  gpio_config_t io_conf = {};
  // disable interrupt
  io_conf.intr_type = GPIO_INTR_DISABLE;
  // set as output mode
  io_conf.mode = GPIO_MODE_OUTPUT;
  // bit mask of the pins that you want to set,e.g.GPIO18/19
  io_conf.pin_bit_mask = ((1ULL << VALVE_OUTPUT) | (1ULL << FLASH_OUTPUT) | (1ULL << CAMERA_OUTPUT));
  // disable pull-down mode
  io_conf.pull_down_en = (gpio_pulldown_t)1;
  // disable pull-up mode
  io_conf.pull_up_en = (gpio_pullup_t)0;
  // configure GPIO with the given settings
  gpio_config(&io_conf);
}
//-------------------------------------------------- END BUSINESS REGION -----------------------------
void setup()
{
  Serial.begin(9600);
  delay(1000);
  configureGPIO();

  FPSerial.begin(9600, SERIAL_8N1, /*rx =*/GPIO_NUM_23, /*tx =*/GPIO_NUM_22);
  ESP_LOGI(TAG, "Initializing DFPlayer (may take 3 to 5 seconds)");

  if (!myDFPlayer.begin(FPSerial, /*isACK = */ true, /*doReset = */ true))
  { // Use serial to communicate with mp3.
    Serial.println(F("Unable to begin:"));
    Serial.println(F("1.Please recheck the connection!"));
    Serial.println(F("2.Please insert the SD card!"));
    while (true)
    {
      delay(0); // Code to compatible with ESP8266 watch dog.
    }
  }
  ESP_LOGI(TAG, "DFPlayer online");

  myDFPlayer.volume(10); // Set volume value. From 0 to 30
  myDFPlayer.play(1);

  loadSettings();

  nextion::begin(Serial2, 9600);
  nextion::sendCommand("thsp=600");
  nextion::sendCommand("thup=1");

  encoderSetup();

  buttonSetup();

  defineStateMachine();

  nextion::onTouch(onDisplayTouch);

  xTaskCreate(process_countdown_queue, "countdown", 2048, nullptr, 5, &task_handle_countdown);
  xTaskCreate(process_release_drop_queue, "drop_release", 2048, nullptr, 5, &task_drop_release);
  xTaskCreate(process_camera_fire_queue, "camera_fire", 2048, nullptr, 5, &task_camera_fire);
  xTaskCreate(process_flash_fire_queue, "flash_fire", 2048, nullptr, 5, &task_flash_fire);
}
void selectField(int previousSelected, int selected)
{
  switch (previousSelected)
  {
  case DELAY_FIELD:
    nextion::sendCommand("delay_ms.picc=0");
    break;
  case COUNTDOWN_FIELD:
    nextion::sendCommand("countdown.picc=0");
    break;
  case DROPSIZE_FIELD:
    nextion::sendCommand("drop_size.picc=0");
    break;
  case DROPCOUNT_FIELD:
    nextion::sendCommand("drops_count.picc=0");
    break;
  case INTERVAL_FIELD:
    nextion::sendCommand("interval.picc=0");
    break;

  default:
    break;
  }
  ESP_LOGD(TAG, "Selected: %d", selected);
  switch (selected)
  {
  case DELAY_FIELD:
    nextion::sendCommand("delay_ms.picc=1");
    break;
  case COUNTDOWN_FIELD:
    ESP_LOGD(TAG, "Selecting countdown");
    nextion::sendCommand("countdown.picc=2");
    break;
  case DROPSIZE_FIELD:
    nextion::sendCommand("drop_size.picc=4");
    break;
  case DROPCOUNT_FIELD:
    nextion::sendCommand("drops_count.picc=3");
    break;
  case INTERVAL_FIELD:
    nextion::sendCommand("interval.picc=5");
    break;

  default:
    break;
  }
  selectedField = selected;
}

void loop()
{
  nextion::processEvents();
  machine.run();
}

void encoderSetup()
{
  Encoder_state = params;

  // setup ESPRotary Encoder
  r.begin(ROTARY_ENCODER_DT_PIN, ROTARY_ENCODER_CLK_PIN, CLICKS_PER_STEP);
  r.setChangedHandler(rotate);
  r.setLeftRotationHandler(showDirection);
  r.setRightRotationHandler(showDirection);

  ESP_LOGD(TAG, "Setting up tasks.");
  // Upon setup this is the only task running; suspend all others.
  taskCore = 0; // use primary core ro monitor rotary encoder
  xTaskCreatePinnedToCore(
      EncoderTask,     /* Function to implement the task */
      "EncoderTask",   /* Name of the task */
      15000,           /* Stack size in words; not necessarily optimized*/
      NULL,            /* Task input parameter */
      2,               /* Priority of the task */
      &Encoder_Handle, /* Handle for start, stopping, resuming task*/
      taskCore);       /* Core where the task should run */
  ESP_LOGD(TAG, "Encoder task started.");
}

void rotate(ESPRotary &r)
{
  if (currentPage == 1)
  {

    ESP_LOGD(TAG, "Encoder position: %d", (int)r.getPosition());
    Encoder_state.rotar_state = r.getPosition();
    bool increment = ((int8_t)r.getDirection()) == 1;

    switch (selectedField)
    {
    case DELAY_FIELD:
      if (increment)
      {
        delayFirstDrop++;
      }
      else if (delayFirstDrop > 0)
      {
        delayFirstDrop--;
      }
      delayFirstDropField.setValue(delayFirstDrop);
      break;
    case COUNTDOWN_FIELD:
      if (increment)
      {
        countDownStart++;
      }
      else if (countDownStart > 0)
      {
        countDownStart--;
      }
      countDownField.setValue(countDownStart);
      countDownValue = countDownStart.load();
      break;

    case DROPSIZE_FIELD:
      if (increment)
      {
        dropSize++;
      }
      else if (dropSize > 20)
      {
        dropSize--;
      }
      dropSizeField.setValue(dropSize);
      break;

    case DROPCOUNT_FIELD:
      if (increment)
      {
        dropCount++;
      }
      else if (dropCount > 1)
      {
        dropCount--;
      }
      dropCountField.setValue(dropCount);
      break;

    case INTERVAL_FIELD:
      if (increment)
      {
        interval++;
      }
      else if (interval > 1)
      {
        interval--;
      }
      intervalField.setValue(interval);
      break;

    default:
      break;
    }
  }
  else
  {
    ESP_LOGD(TAG, "Encoder changed");
    encoderChanged = true;
  }
}

// on left or right rotation
void showDirection(ESPRotary &r)
{
  ESP_LOGD(TAG, "Encoder direction: %s", r.directionToString(r.getDirection()).c_str());
  Encoder_state.rotar_direction = (int8_t)r.getDirection(); //  1 if CW; 255 if CCW
}

//--------------------------

void initConfigurePage()
{
  delayFirstDropField.setValue(delayFirstDrop);
  countDownField.setValue(countDownStart);
  dropSizeField.setValue(dropSize);
  dropCountField.setValue(dropCount);
  intervalField.setValue(interval);
  /*if (selectedField == 1)
  {
    nextion::sendCommand("background.pic=1");
  }
  else
  {
    nextion::sendCommand("background.pic=0");
  }*/
}

// Called from loop(), through nextion::processEvents().
void onDisplayTouch(uint8_t page, uint8_t component, bool pressed)
{
  // Same behaviour as the former attachPop(): react on release, configure page only.
  if (pressed || page != CONFIGURE_PAGE)
  {
    return;
  }
  switch (component)
  {
  case DELAY_FIELD:
  case COUNTDOWN_FIELD:
  case DROPSIZE_FIELD:
  case DROPCOUNT_FIELD:
  case INTERVAL_FIELD:
    ESP_LOGD(TAG, "Selection %d -> %d", selectedField.load(), component);
    selectField(selectedField, component);
    break;

  default:
    break;
  }
}

//-------------------------------------

void goToPurge()
{
  purgeRequested = true;
  nextion::sendCommand("page 3");
}

void ConfigureStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "ConfigureStateMethod");
    startTime = millis();
    lauchButton.attachClick(buttonClick);
    lauchButton.attachLongPressStop(goToPurge);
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
    xTaskNotify(task_handle_countdown, 0, eSetValueWithOverwrite);
  }
}

void WaitStateMethod()
{
  if (machine.executeOnce)
  {
    ESP_LOGI(TAG, "WaitStateMethod");
  }
}

void PurgeLongPressReleased()
{
  // do nothing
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
  vTaskDelay(dropSize / portTICK_PERIOD_MS);
  gpio_set_level(VALVE_OUTPUT, 0);
}

void PurgeStateMethod()
{
  if (machine.executeOnce)
  {
    purgeRequested = false;
    currentPage = 2;
    ESP_LOGI(TAG, "PurgeStateMethod");
    lauchButton.attachLongPressStop(PurgeReleased);
    lauchButton.attachLongPressStart(PurgePressed);
    lauchButton.attachClick(DropOnceOnPurge);
  }
}

bool transitionConfigureToReady()
{

  if (launchPressed.exchange(false))
  {
    saveSettings();
    nextion::sendCommand("page 2");
    runningCountDownField.setValue(countDownValue);
    currentPage = 2;
    return true;
  }

  return false;
}

bool transitionReadyToLaunch()
{

  if (launchPressed.exchange(false))
  {
    return true;
  }

  return false;
}

bool transitionReadyToConfigure()
{
  if (encoderChanged.exchange(false))
  {
    nextion::sendCommand("page 1");
    initConfigurePage();
    currentPage = 1;
    return true;
  }
  return false;
}

bool transitionInitialToConfigure()
{
  unsigned long curentTime = millis();
  if (curentTime > startTime + 3000)
  {
    nextion::sendCommand("page 1");
    initConfigurePage();
    currentPage = 1;
    return true;
  }
  return false;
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
  unsigned long curentTime = millis();
  if (curentTime > (startTime + 5000))
  {
    runningCountDownField.setValue(countDownStart);
    countDownValue = countDownStart.load();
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
    nextion::sendCommand("page 1");
    initConfigurePage();
    currentPage = 1;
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

void defineStateMachine()
{
  State *InitialState = machine.addState([]()
                                         {
 
  if(machine.executeOnce){
    startTime = millis();
    ESP_LOGI(TAG, "Execute Once: Initial state");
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

void loadSettings()
{

  bool hasPref = preferences.begin("drop", false);
  if (hasPref)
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

static void process_countdown_queue(void *pvParameters)
{

  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

    // The camera opens 1 s before the drop. With a countdown of 0 or 1, the
    // loop below never reaches 1, so open it right away.
    if (countDownValue <= 1)
    {
      ESP_LOGI(TAG, "Camera fire");
      xTaskNotify(task_camera_fire, 0, eSetValueWithOverwrite);
    }

    while (countDownValue > 0)
    {
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      int remaining = --countDownValue;
      myDFPlayer.play(remaining + 1);
      runningCountDownField.setValue(remaining);
      ESP_LOGD(TAG, "Countdown: %d", remaining);
      if (remaining == 1)
      {
        ESP_LOGI(TAG, "Camera fire");
        xTaskNotify(task_camera_fire, 0, eSetValueWithOverwrite);
      }
    }

    if (countDownValue == 0)
    {
      ESP_LOGI(TAG, "Drop release");
      xTaskNotify(task_drop_release, 0, eSetValueWithOverwrite);
    }
  }
}
static void process_camera_fire_queue(void *pvParameters)
{

  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "Trigger camera (%d ms)", cameraPulseWidth);
    gpio_set_level(CAMERA_OUTPUT, 1);
    vTaskDelay(cameraPulseWidth / portTICK_PERIOD_MS);
    gpio_set_level(CAMERA_OUTPUT, 0);
    ESP_LOGI(TAG, "Release trigger camera");
  }
}

static void process_flash_fire_queue(void *pvParameters)
{

  for (;;)
  {
    double delay = 0;

    delay = delayFirstDrop;
    ESP_LOGI(TAG, "Using the flash trigger delay %lf", delay);

    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    vTaskDelay((delay) / portTICK_PERIOD_MS);
    ESP_LOGI(TAG, "fired after %f!", delay);

    gpio_set_level(FLASH_OUTPUT, 1);
    vTaskDelay(flashPulseWidth / portTICK_PERIOD_MS);
    gpio_set_level(FLASH_OUTPUT, 0);
  }
}

static void process_release_drop_queue(void *pvParameters)
{

  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    ESP_LOGI(TAG, "One drop released!");

    gpio_set_level(VALVE_OUTPUT, 1);
    vTaskDelay(dropSize / portTICK_PERIOD_MS);
    gpio_set_level(VALVE_OUTPUT, 0);

    // Trigger the flash
    xTaskNotify(task_flash_fire, 0, eSetValueWithOverwrite);

    if (dropCount > 1)
    {
      for (int i = 0; i < dropCount - 1; i++)
      {
        ESP_LOGI(TAG, "Another drop released!");
        vTaskDelay(interval / portTICK_PERIOD_MS);
        gpio_set_level(VALVE_OUTPUT, 1);
        vTaskDelay(dropSize / portTICK_PERIOD_MS);
        gpio_set_level(VALVE_OUTPUT, 0);
      }
    }
  }
}
