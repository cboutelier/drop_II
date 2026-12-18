#pragma once

// State machine of the device, run from loop():
//
//   Initial --3 s--> Configure --launch--> Ready --launch--> Launch
//                    ^   |  ^               |                  |
//          encoder   |   |  +----encoder----+          countdown at 0
//                    | long press                              v
//                    |   v                     Ready <--5 s-- Wait
//                    Purge

// Defines the states and transitions.
void controllerSetup();

// Runs the current state and its transitions.
void controllerRun();
