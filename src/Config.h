#pragma once

#include <Arduino.h>

// Wiring and task settings shared by the modules.

// Outputs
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

// Stack size of the application tasks, in bytes on ESP32. Build with
// CORE_DEBUG_LEVEL=4 to log the margin left on each of them after every shot.
#define TASK_STACK_SIZE 4096
