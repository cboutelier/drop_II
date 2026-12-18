#pragma once

#include <Arduino.h>
#include <atomic>

// Countdown, camera, and start of the drop/flash sequence.

// Seconds left before the shot: set from countDownStart by loop() and the
// encoder task, decremented by the countdown task.
extern std::atomic<int> countDownValue;

extern TaskHandle_t countdownTaskHandle;
extern TaskHandle_t cameraTaskHandle;

// Starts the countdown and camera tasks.
void shootingSetup();

// Starts the countdown; the sequence follows when it reaches 0.
void startCountdown();
