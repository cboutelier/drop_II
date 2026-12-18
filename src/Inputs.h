#pragma once

#include <Arduino.h>
#include <OneButton.h>
#include <atomic>

// Rotary encoder and launch button, each polled by its own task.

// Events raised by the input tasks, consumed by the state machine in loop()
// with exchange(false), so that none can be lost.
extern std::atomic<bool> launchPressed;
extern std::atomic<bool> encoderChanged;
extern std::atomic<bool> purgeRequested;

// Each state of the state machine sets its click and long press actions.
extern OneButton launchButton;

extern TaskHandle_t encoderTaskHandle;
extern TaskHandle_t launchButtonTaskHandle;

// Starts the encoder and launch button tasks.
void inputsSetup();

// Default click handler of the launch button: raises launchPressed.
void buttonClick();
