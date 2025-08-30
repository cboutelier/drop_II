#include <Arduino.h>
#include <Nextion.h>
#include <ESPRotary.h>
#include "OneButton.h"
#include <StateMachine.h>
#include <Preferences.h>
#include "DFRobotDFPlayerMini.h"

// #define DEBUG_SERIAL_ENABLE

StateMachine machine = StateMachine();
extern bool launchPressed;
extern bool encoderChanged;
extern bool purgeRequested;
extern int currentPage;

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
  String taskMessage = "Task running on core ";
  taskMessage = taskMessage + xPortGetCoreID();
  Serial.println(taskMessage);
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
  String taskMessage = "Task running on core ";
  taskMessage = taskMessage + xPortGetCoreID();
  Serial.println(taskMessage);
  while (true)
  {
    lauchButton.tick();
    vTaskDelay(10);
  }
}
void buttonClick()
{
  Serial.println("Button launch clicked...");
  launchPressed = true;
}

void buttonSetup()
{
  lauchButton.setup(LAUNCH_BUTTON_PIN, INPUT_PULLUP, true);
  lauchButton.attachClick(buttonClick);

  Serial.println("Setting up button task.");

  taskCore = 1; // use primary core ro monitor rotary encoder
  xTaskCreatePinnedToCore(
      LaunchButtongTask,    /* Function to implement the task */
      "LaunchButtonTask",   /* Name of the task */
      15000,                /* Stack size in words; not necessarily optimized*/
      NULL,                 /* Task input parameter */
      2,                    /* Priority of the task */
      &LaunchButton_Handle, /* Handle for start, stopping, resuming task*/
      taskCore);            /* Core where the task should run */
  Serial.println("Launch button task started.");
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

NexPage configurePage = NexPage(1, 0, "configure");
NexNumber delayFirstDropField = NexNumber(1, 2, "delay_ms");
NexNumber countDownField = NexNumber(1, 6, "countdown");
NexNumber dropSizeField = NexNumber(1, 5, "drop_size");
NexNumber dropCountField = NexNumber(1, 4, "drops_count");
NexNumber intervalField = NexNumber(1, 3, "interval");

NexPage countDownPage = NexPage(2, 0, "countdown");
NexNumber runningCountDownField = NexNumber(2, 1, "coundown_v");

NexTouch *nex_listen_list[] = {
    &delayFirstDropField,
    &countDownField,
    &dropSizeField,
    &dropCountField,
    &intervalField,
    &runningCountDownField,

    NULL};

void selectField(int previousSelected, int selected);
void fieldPressed(void *ptr);
void initMainPage();

//-------------------------------------------------- END NEXTION REGION -----------------------------

#define FPSerial Serial1
DFRobotDFPlayerMini myDFPlayer;

//-------------------------------------------------- BUSINESS REGION -----------------------------
Preferences preferences;

int delayFirstDrop = 456;
int countDownStart = 5;
int countDownValue = 0;
// Size of the drop in ms
int dropSize = 30;

// Number of drops to launch
int dropCount = 1;

// Interval between drops
int interval = 120;

int selectedField = 1;

bool launchPressed = false;
bool encoderChanged = false;
bool purgeRequested = false;
int currentPage = 0;

int cameraPulseWidth = 2500;
int flashPulseWidth = 10;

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
  Serial.println();
  Serial.println(F("DFRobot DFPlayer Mini Demo"));
  Serial.println(F("Initializing DFPlayer ... (May take 3~5 seconds)"));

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
  Serial.println(F("DFPlayer Mini online."));

  myDFPlayer.volume(10); // Set volume value. From 0 to 30
  myDFPlayer.play(1);

  loadSettings();

  nexInit();
  sendCommand("thsp=600");
  sendCommand("thup=1");

  encoderSetup();

  buttonSetup();

  defineStateMachine();

  // delayZone.attachPush(p0_b0_Push, &delayZone);
  delayFirstDropField.attachPop(fieldPressed, &delayFirstDropField);
  countDownField.attachPop(fieldPressed, &countDownField);
  dropCountField.attachPop(fieldPressed, &dropCountField);
  dropSizeField.attachPop(fieldPressed, &dropSizeField);
  intervalField.attachPop(fieldPressed, &intervalField);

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
    sendCommand("delay_ms.picc=0");
    break;
  case COUNTDOWN_FIELD:
    sendCommand("countdown.picc=0");
    break;
  case DROPSIZE_FIELD:
    sendCommand("drop_size.picc=0");
    break;
  case DROPCOUNT_FIELD:
    sendCommand("drops_count.picc=0");
    break;
  case INTERVAL_FIELD:
    sendCommand("interval.picc=0");
    break;

  default:
    break;
  }
  Serial.print("Selected: ");
  Serial.println(selected);
  switch (selected)
  {
  case DELAY_FIELD:
    sendCommand("delay_ms.picc=1");
    break;
  case COUNTDOWN_FIELD:
    Serial.println("Selecting countdown");
    sendCommand("countdown.picc=2");
    break;
  case DROPSIZE_FIELD:
    sendCommand("drop_size.picc=4");
    break;
  case DROPCOUNT_FIELD:
    sendCommand("drops_count.picc=3");
    break;
  case INTERVAL_FIELD:
    sendCommand("interval.picc=5");
    break;

  default:
    break;
  }
  selectedField = selected;
}

void loop()
{
  nexLoop(nex_listen_list);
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

  Serial.println("Setting up tasks.");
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
  Serial.println("Encoder task started.");
}

void rotate(ESPRotary &r)
{
  if (currentPage == 1)
  {

    Serial.print("rotar position now: ");
    Serial.println(r.getPosition());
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
      countDownValue = countDownStart;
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
    Serial.println("Encoder changed");
    encoderChanged = true;
  }
}

// on left or right rotation
void showDirection(ESPRotary &r)
{
  Serial.println(r.directionToString(r.getDirection()));    // converts to "LEFT" or "RIGHT"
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
    sendCommand("background.pic=1");
  }
  else
  {
    sendCommand("background.pic=0");
  }*/
}

void fieldPressed(void *ptr)
{
  NexNumber *n = (NexNumber *)ptr;
  Serial.print("previous selection ");
  Serial.print(selectedField);
  Serial.print(" new selection : ");
  Serial.println(n->getObjCid());
  selectField(selectedField, n->getObjCid());
}

//-------------------------------------

void goToPurge()
{
  purgeRequested = true;
  sendCommand("page 3");
}

void ConfigureStateMethod()
{
  if (machine.executeOnce)
  {
    Serial.println("ConfigureStateMethod");
    startTime = millis();
    lauchButton.attachClick(buttonClick);
    lauchButton.attachLongPressStop(goToPurge);
  }
}

void ReadyStateMethod()
{
  if (machine.executeOnce)
  {
    Serial.println("ReadyStateMethod");
  }
}

void LaunchStateMethod()
{
  if (machine.executeOnce)
  {
    Serial.println("LaunchStateMethod");
    startTime = millis();
    xTaskNotify(task_handle_countdown, 0, eSetValueWithOverwrite);
  }
}

void WaitStateMethod()
{
  if (machine.executeOnce)
  {
    Serial.println("WaitStateMethod");
  }
}

void PurgeLongPressReleased()
{
  // do nothing
}

void PurgePressed()
{
  Serial.println("purging");
  gpio_set_level(VALVE_OUTPUT, 1);
}

void PurgeReleased()
{
  gpio_set_level(VALVE_OUTPUT, 0);
  Serial.println("StopPurging");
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
    Serial.println("PurgeStateMethod");
    lauchButton.attachLongPressStop(PurgeReleased);
    lauchButton.attachLongPressStart(PurgePressed);
    lauchButton.attachClick(DropOnceOnPurge);
  }
}

bool transitionConfigureToReady()
{

  if (launchPressed)
  {
    launchPressed = false;
    saveSettings();
    sendCommand("page 2");
    runningCountDownField.setValue(countDownValue);
    currentPage = 2;
    return true;
  }

  return false;
}

bool transitionReadyToLaunch()
{

  if (launchPressed)
  {
    launchPressed = false;
    return true;
  }

  return false;
}

bool transitionReadyToConfigure()
{
  if (encoderChanged)
  {
    encoderChanged = false;
    sendCommand("page 1");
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
    sendCommand("page 1");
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
    countDownValue = countDownStart;
    return true;
  }
  return false;
}

bool transitionPurgeToConfigure()
{
  if (encoderChanged)
  {
    Serial.println("Quitting purge...");
    purgeRequested = false;
    encoderChanged = false;
    sendCommand("page 1");
    initConfigurePage();
    currentPage = 1;
    return true;
  }
  return false;
}

bool transitionConfigureToPurge()
{
  if (purgeRequested)
  {
    Serial.println("Transition configure to purge");
    purgeRequested = false;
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
    Serial.println("Execute Once: Initial state");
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

  Serial.println("------------------------------");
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
    Serial.println("no pref");
  }
  countDownValue = countDownStart;
  Serial.println("------------------------------");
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
    while (countDownValue > 0)
    {
      vTaskDelay(1000 / portTICK_PERIOD_MS);

      countDownValue--;
      myDFPlayer.play(countDownValue + 1);
      runningCountDownField.setValue(countDownValue);
      ESP_LOGI("TAG", "current: %lu vs expected:  %u ", dropper.currentCountDownValue, dropper.cameraCountDownTrigger);
      Serial.print("Current count down value:");
      Serial.println(countDownValue);
      if (countDownValue == 1)
      {
        Serial.println("Camera fire");
        xTaskNotify(task_camera_fire, 0, eSetValueWithOverwrite);
      }
    }

    if (countDownValue == 0)
    {
      ESP_LOGI("TAG", "Drop release");
      xTaskNotify(task_drop_release, 0, eSetValueWithOverwrite);
    }
  }
}
static void process_camera_fire_queue(void *pvParameters)
{

  for (;;)
  {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    Serial.println("Trigger camera");
    gpio_set_level(CAMERA_OUTPUT, 1);
    Serial.println(cameraPulseWidth);
    vTaskDelay(cameraPulseWidth / portTICK_PERIOD_MS);
    gpio_set_level(CAMERA_OUTPUT, 0);
    Serial.println("Release trigger camera");
  }
}

static void process_flash_fire_queue(void *pvParameters)
{

  for (;;)
  {
    double delay = 0;

    delay = delayFirstDrop;
    ESP_LOGI("TAG", "Using the flash trigger delay %lf", delay);

    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    vTaskDelay((delay) / portTICK_PERIOD_MS);
    ESP_LOGI("TAG", "fired after %f!", delay);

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
    ESP_LOGI("TAG", "One drop released!");

    gpio_set_level(VALVE_OUTPUT, 1);
    vTaskDelay(dropSize / portTICK_PERIOD_MS);
    gpio_set_level(VALVE_OUTPUT, 0);

    // Trigger the flash
    xTaskNotify(task_flash_fire, 0, eSetValueWithOverwrite);

    if (dropCount > 1)
    {
      for (int i = 0; i < dropCount - 1; i++)
      {
        ESP_LOGI("TAG", "Another drop released!");
        vTaskDelay(interval / portTICK_PERIOD_MS);
        gpio_set_level(VALVE_OUTPUT, 1);
        vTaskDelay(dropSize / portTICK_PERIOD_MS);
        gpio_set_level(VALVE_OUTPUT, 0);
      }
    }
  }
}
