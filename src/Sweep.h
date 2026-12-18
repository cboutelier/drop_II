#pragma once

#include <atomic>

// Sweep mode: after each shot, the interval between drops moves by a step,
// to find the height of the collision over a series of shots without
// touching the encoder.
//
// On the configure page, a double click on the launch button turns it on or
// off. Right after turning it on, the encoder sets the step (help text shows
// it) until a field is touched.

extern std::atomic<bool> sweepActive;
// True while the encoder adjusts the step instead of the selected field.
extern std::atomic<bool> sweepEditingStep;
extern std::atomic<int> sweepStep; // ms per shot, never 0

// Double click handler: turns the sweep on or off (configure page only).
void sweepToggle();

// Encoder while editing the step.
void sweepAdjustStep(int delta);

// Ends the step edition (field touched, page left).
void sweepStopEditing();

// Called once per shot, after the sequence: moves the interval.
void sweepAfterShot();

// Writes the help text describing the sweep into buffer.
void sweepDescribe(char *buffer, int size);
