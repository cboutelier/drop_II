#include <Arduino.h>
#include <Nextion.h>
#include <ESPRotary.h>

// #define DEBUG_SERIAL_ENABLE

//-------------------------------------------------- ENCODER REGION -----------------------------

// Define Rotary Encoder pins
#define ROTARY_ENCODER_CLK_PIN 32 // called A in library
#define ROTARY_ENCODER_DT_PIN 35  // called B in library
#define ROTARY_ENCODER_BUTTON_PIN 34
#define CLICKS_PER_STEP 4

void encoderSetup();
void rotate(ESPRotary &r);
void showDirection(ESPRotary &r);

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

NexPage mainPage = NexPage(0, 0, "page0");
NexNumber delayFirstDropField = NexNumber(0, 2, "delay_ms");
NexNumber countDownField = NexNumber(0, 6, "countdown");
NexNumber dropSizeField = NexNumber(0, 5, "drop_size");
NexNumber dropCountField = NexNumber(0, 4, "drops_count");
NexNumber intervalField = NexNumber(0, 3, "interval");

NexTouch *nex_listen_list[] = {
    &delayFirstDropField,
    &countDownField,
    &dropSizeField,
    &dropCountField,
    &intervalField,

    NULL};

void selectField(int previousSelected, int selected);
void fieldPressed(void *ptr);
void initMainPage();

//-------------------------------------------------- END NEXTION REGION -----------------------------

//-------------------------------------------------- BUSINESS REGION -----------------------------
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

//-------------------------------------------------- END BUSINESS REGION -----------------------------
void setup()
{
  Serial.begin(9600);
  delay(1000);

  nexInit();
  sendCommand("thsp=60");
  sendCommand("thup=1");

  encoderSetup();

  initMainPage();

  // delayZone.attachPush(p0_b0_Push, &delayZone);
  delayFirstDropField.attachPop(fieldPressed, &delayFirstDropField);
  countDownField.attachPop(fieldPressed, &countDownField);
  dropCountField.attachPop(fieldPressed, &dropCountField);
  dropSizeField.attachPop(fieldPressed, &dropSizeField);
  intervalField.attachPop(fieldPressed, &intervalField);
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

// on left or right rotation
void showDirection(ESPRotary &r)
{
  Serial.println(r.directionToString(r.getDirection()));    // converts to "LEFT" or "RIGHT"
  Encoder_state.rotar_direction = (int8_t)r.getDirection(); //  1 if CW; 255 if CCW
}

//--------------------------

void initMainPage()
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
