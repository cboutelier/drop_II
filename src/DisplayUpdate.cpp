#include "DisplayUpdate.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>

#include "Config.h"

static const char *TAG = "update";

// Access point of the update mode.
static const char *const AP_SSID = "drop_II";
static const char *const AP_PASSWORD = "dropdrop"; // 8 characters at least

// Baud rate of the display in normal use (see setup()).
static const uint32_t DISPLAY_BAUD = 9600;
// Upload baud rate: 115200 works with every display firmware. Faster rates
// (up to 921600) need a display updated with Nextion Editor 0.58 or later.
static const uint32_t UPLOAD_FALLBACK_BAUD = 115200;
static const uint32_t UPLOAD_FAST_BAUD = 512000;

static const size_t CHUNK_SIZE = 4096;
static const uint8_t ACK = 0x05;
static const uint32_t COMMAND_ACK_TIMEOUT_MS = 2000; // 500 ms in the protocol
static const uint32_t CHUNK_ACK_TIMEOUT_MS = 5000;   // not given by the protocol

static HardwareSerial &display = Serial2;
static WebServer server(80);

// State of the upload in progress, used by the web server handlers only.
static uint8_t chunk[CHUNK_SIZE];
static size_t chunkLength;
static size_t expectedSize;
static size_t sentSize;
static bool uploadStarted;
static String uploadError;

static const char PAGE[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="fr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>drop_II - mise a jour de l'ecran</title>
<style>
body{font-family:system-ui,sans-serif;max-width:32rem;margin:2rem auto;padding:0 1rem;color:#1f2933}
h1{font-size:1.3rem}progress{width:100%;height:1.2rem}button{font-size:1rem;padding:.4rem 1rem}
#msg{margin-top:1rem;white-space:pre-line}
</style></head><body>
<h1>Mise &agrave; jour de l'&eacute;cran Nextion</h1>
<p>Choisir le fichier <b>.tft</b> compil&eacute; par Nextion Editor, puis l'envoyer.
Ne pas couper l'alimentation pendant le transfert.</p>
<p><input type="file" id="file" accept=".tft"></p>
<p><button id="send">Envoyer</button></p>
<progress id="bar" max="1" value="0"></progress>
<div id="msg"></div>
<script>
const msg = document.getElementById('msg'), bar = document.getElementById('bar');
document.getElementById('send').onclick = () => {
  const file = document.getElementById('file').files[0];
  if (!file) { msg.textContent = 'Aucun fichier choisi.'; return; }
  const data = new FormData();
  data.append('tft', file);
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/upload?size=' + file.size);
  const start = Date.now();
  xhr.upload.onprogress = e => {
    bar.max = e.total; bar.value = e.loaded;
    const s = (Date.now() - start) / 1000;
    msg.textContent = Math.round(100 * e.loaded / e.total) + ' %, ' + Math.round(s) + ' s';
  };
  xhr.onload = () => { msg.textContent = xhr.responseText; };
  xhr.onerror = () => { msg.textContent = 'Connexion perdue pendant le transfert.'; };
  msg.textContent = 'Envoi...';
  xhr.send(data);
};
</script></body></html>)html";

//-------------------------------------------------- DISPLAY -----------------------------

static void sendRaw(const char *text)
{
  display.print(text);
  display.write(0xFF);
  display.write(0xFF);
  display.write(0xFF);
}

static void clearInput()
{
  while (display.available())
  {
    display.read();
  }
}

// Reads the display's answer for timeoutMs.
static String readAnswer(uint32_t timeoutMs)
{
  String answer;
  uint32_t start = millis();
  while (millis() - start < timeoutMs)
  {
    while (display.available())
    {
      answer += char(display.read());
    }
    delay(1);
  }
  return answer;
}

static bool waitAck(uint32_t timeoutMs)
{
  uint32_t start = millis();
  while (millis() - start < timeoutMs)
  {
    if (display.available() && display.read() == ACK)
    {
      return true;
    }
    delay(1);
  }
  return false;
}

// Handshake at the normal baud rate. Returns the upload baud rate, or 0 if
// the display does not answer.
static uint32_t connectDisplay()
{
  display.updateBaudRate(DISPLAY_BAUD);
  for (int attempt = 0; attempt < 3; attempt++)
  {
    clearInput();
    sendRaw("");
    // Leaves the protocol reparse mode, if the project uses it.
    sendRaw("DRAKJHSUYDGBNCJHGJKSHBDN");
    sendRaw("connect");
    String answer = readAnswer(500);
    int at = answer.indexOf("comok");
    if (at >= 0)
    {
      // comok touch,reserved,model,fw,mcu,serial,flash[-x]: a hyphen in the
      // last field means the 13 baud rates (up to 921600) are supported.
      String reply = answer.substring(at);
      int end = reply.indexOf(char(0xFF));
      if (end >= 0)
      {
        reply = reply.substring(0, end);
      }
      int lastComma = reply.lastIndexOf(',');
      bool fast = lastComma >= 0 && reply.indexOf('-', lastComma) >= 0;
      ESP_LOGI(TAG, "Display: %s", reply.c_str());
      return fast ? UPLOAD_FAST_BAUD : UPLOAD_FALLBACK_BAUD;
    }
    delay(135); // (1000000 / 9600) + 30 ms between attempts
  }
  return 0;
}

static bool sendChunk()
{
  display.write(chunk, chunkLength);
  sentSize += chunkLength;
  chunkLength = 0;
  if (!waitAck(CHUNK_ACK_TIMEOUT_MS))
  {
    uploadError = "L'ecran n'a pas confirme la reception (" + String(sentSize) + " octets envoyes).";
    return false;
  }
  return true;
}

static bool startUpload(size_t size)
{
  uint32_t baud = connectDisplay();
  if (baud == 0)
  {
    uploadError = "L'ecran ne repond pas. Couper et remettre l'alimentation, puis reessayer.";
    return false;
  }
  // No sleep during the transfer.
  sendRaw("thsp=0");
  sendRaw("sleep=0");
  char command[48];
  snprintf(command, sizeof(command), "whmi-wri %u,%u,0", (unsigned)size, (unsigned)baud);
  clearInput();
  sendRaw(command);
  display.flush();
  display.updateBaudRate(baud);
  if (!waitAck(COMMAND_ACK_TIMEOUT_MS))
  {
    uploadError = "L'ecran a refuse le transfert.";
    return false;
  }
  ESP_LOGI(TAG, "Upload of %u bytes at %u baud", (unsigned)size, (unsigned)baud);
  return true;
}

//-------------------------------------------------- WEB SERVER -----------------------------

static void onUploadData()
{
  HTTPUpload &upload = server.upload();
  switch (upload.status)
  {
  case UPLOAD_FILE_START:
    chunkLength = 0;
    sentSize = 0;
    uploadError = "";
    expectedSize = server.arg("size").toInt();
    uploadStarted = false;
    if (expectedSize == 0 || !upload.filename.endsWith(".tft"))
    {
      uploadError = "Il faut choisir un fichier .tft.";
      return;
    }
    uploadStarted = startUpload(expectedSize);
    break;
  case UPLOAD_FILE_WRITE:
    for (size_t i = 0; i < upload.currentSize && uploadError.isEmpty(); i++)
    {
      chunk[chunkLength++] = upload.buf[i];
      if (chunkLength == CHUNK_SIZE)
      {
        sendChunk();
      }
    }
    break;
  case UPLOAD_FILE_END:
    if (uploadError.isEmpty() && chunkLength > 0)
    {
      sendChunk();
    }
    if (uploadError.isEmpty() && sentSize != expectedSize)
    {
      uploadError = "Taille recue incorrecte (" + String(sentSize) + " octets sur " + String(expectedSize) + ").";
    }
    break;
  case UPLOAD_FILE_ABORTED:
    uploadError = "Transfert interrompu.";
    break;
  }
}

static void onUploadDone()
{
  if (!uploadError.isEmpty())
  {
    ESP_LOGE(TAG, "Upload failed: %s", uploadError.c_str());
    String text = "Echec : " + uploadError;
    if (uploadStarted)
    {
      text += "\nL'ecran attend un nouveau transfert : couper et remettre l'alimentation, maintenir le "
              "bouton de lancement, puis recommencer. La carte microSD reste un recours.";
    }
    server.send(500, "text/plain; charset=utf-8", text);
    return;
  }
  ESP_LOGI(TAG, "Upload done");
  server.send(200, "text/plain; charset=utf-8",
              "Termine. L'ecran redemarre sur le nouveau projet, puis le boitier redemarre.");
  // Let the answer go out and the display finish its own restart.
  delay(5000);
  ESP.restart();
}

//-------------------------------------------------- PUBLIC -----------------------------

bool displayUpdateRequested()
{
  pinMode(LAUNCH_BUTTON_PIN, INPUT_PULLUP);
  delay(20);
  return digitalRead(LAUNCH_BUTTON_PIN) == LOW;
}

void runDisplayUpdate()
{
  ESP_LOGI(TAG, "Display update mode");
  display.begin(DISPLAY_BAUD);
  // Purge page title (10 characters at most): shows the mode on the display.
  sendRaw("page 3");
  sendRaw("t0.txt=\"MAJ ECRAN\"");

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  ESP_LOGI(TAG, "WiFi \"%s\", page http://%s/", AP_SSID, WiFi.softAPIP().toString().c_str());

  server.on("/", HTTP_GET, []()
            { server.send_P(200, "text/html", PAGE); });
  server.on("/upload", HTTP_POST, onUploadDone, onUploadData);
  server.begin();

  while (true)
  {
    server.handleClient();
    delay(1);
  }
}
