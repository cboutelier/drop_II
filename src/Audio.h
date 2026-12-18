#pragma once

// Spoken countdown played by the DFPlayer Mini (optional).

// Starts the DFPlayer and plays track 1. Does not block if it is missing.
void audioSetup();

// Plays the track of the countdown value n (track n + 1), if the DFPlayer
// answered at startup.
void playCountdown(int n);
