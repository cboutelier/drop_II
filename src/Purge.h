#pragma once

// Purge page: valve control to prime the valve or empty the tank.
//
//   short press   one drop (drop size setting)
//   long press    valve open while held
//   double click  drain: valve open until the next press, 10 min at most
//   triple click  prime: 20 openings of 50 ms to drive the air out, then
//                 3 drops with the shot settings to check them
//
// Any press stops a running drain or prime. The button callbacks only queue
// requests: purgeRun(), called from loop() in the purge state, does the work.

void purgeSetup();

// Button actions of the purge page.
void purgeClick();
void purgeDoubleClick();
void purgeMultiClick();
void purgeLongPressStart();
void purgeLongPressStop();

// Handles the requests, the drain timeout and the prime steps.
void purgeRun();

// Stops everything and closes the valve (leaving the purge page).
void purgeStop();
