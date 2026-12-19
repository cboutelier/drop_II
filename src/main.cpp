// Drop photography controller: see README.md.
//
// Modules:
//   Config      pins and task settings
//   Settings    shot settings, kept in non-volatile memory
//   Screens     Nextion pages, configure page, help texts
//   Inputs      rotary encoder and launch button tasks
//   Audio       spoken countdown (DFPlayer)
//   Shooting    countdown and camera tasks, start of the sequence
//   Sweep       interval sweep over a series of shots
//   Presets     8 slots of settings, presets page
//   Purge       purge page: drop, held opening, drain, prime
//   Controller  state machine
//   DisplayUpdate  display .tft upload over WiFi (launch button held at power-up)
//   ShotSequencer, NextionDisplay: precise drop/flash sequence, display driver
//
// Console logs: level set by CORE_DEBUG_LEVEL in platformio.ini (3 = info,
// 4 = debug, including the Nextion exchanges and the stack margins).

#include <Arduino.h>

#include "Audio.h"
#include "Config.h"
#include "Controller.h"
#include "DisplayUpdate.h"
#include "Inputs.h"
#include "NextionDisplay.h"
#include "Presets.h"
#include "Purge.h"
#include "Screens.h"
#include "Settings.h"
#include "Shooting.h"

static void configureGPIO()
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

void setup()
{
  Serial.begin(9600);
  delay(1000);
  configureGPIO();

  if (displayUpdateRequested())
  {
    runDisplayUpdate(); // does not return
  }

  audioSetup();
  loadSettings();
  presetsSetup();
  purgeSetup();

  nextion::begin(Serial2, 9600);
  nextion::sendCommand("thsp=600"); // sleep after 10 minutes without touch
  nextion::sendCommand("thup=1");   // wake up on touch

  inputsSetup();
  controllerSetup();
  nextion::onTouch(onDisplayTouch);

  shootingSetup();
}

void loop()
{
  nextion::processEvents();
  controllerRun();
}
