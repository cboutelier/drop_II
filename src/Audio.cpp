#include "Audio.h"

#include <Arduino.h>
#include <DFRobotDFPlayerMini.h>

#include "Config.h"

static const char *TAG = "drop";

#define FPSerial Serial1
// Each attempt resets the player and waits up to about 2.2 s for its answer.
#define DFPLAYER_ATTEMPTS 3

static DFRobotDFPlayerMini myDFPlayer;
// Set in audioSetup() before the other tasks start, then only read.
static bool audioAvailable = false;

void audioSetup()
{
  FPSerial.begin(9600, SERIAL_8N1, DFPLAYER_RX_PIN, DFPLAYER_TX_PIN);
  ESP_LOGI(TAG, "Initializing DFPlayer");

  // Retried: when everything powers up together, the player may still be
  // starting (reading the SD card) at the first attempt.
  for (int attempt = 1; attempt <= DFPLAYER_ATTEMPTS && !audioAvailable; attempt++)
  {
    audioAvailable = myDFPlayer.begin(FPSerial, /*isACK = */ true, /*doReset = */ true);
    if (!audioAvailable)
    {
      ESP_LOGW(TAG, "DFPlayer not responding (attempt %d/%d)", attempt, DFPLAYER_ATTEMPTS);
    }
  }

  if (audioAvailable)
  {
    ESP_LOGI(TAG, "DFPlayer online");
    myDFPlayer.volume(10); // 0 to 30
    myDFPlayer.play(1);
  }
  else
  {
    // Not fatal: shooting works without the spoken countdown.
    Serial.println(F("DFPlayer unavailable (check its wiring and SD card): no spoken countdown."));
  }
}

void playCountdown(int n)
{
  if (audioAvailable)
  {
    myDFPlayer.play(n + 1);
  }
}
