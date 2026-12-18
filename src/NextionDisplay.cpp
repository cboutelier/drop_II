#include "NextionDisplay.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

namespace nextion
{
  namespace
  {
    constexpr const char *TAG = "nextion";

    // Room for a text attribute of 255 characters (the Nextion maximum).
    constexpr size_t MAX_COMMAND_LENGTH = 300;
    constexpr UBaseType_t COMMAND_QUEUE_LENGTH = 16;
    constexpr UBaseType_t EVENT_QUEUE_LENGTH = 8;
    constexpr TickType_t ENQUEUE_TIMEOUT = pdMS_TO_TICKS(100);
    // Longest wait for a command before checking incoming bytes again.
    constexpr TickType_t IDLE_POLL = pdMS_TO_TICKS(5);

    constexpr uint8_t TOUCH_EVENT = 0x65;
    constexpr uint8_t TERMINATOR = 0xFF;

    struct Command
    {
      char text[MAX_COMMAND_LENGTH + 1];
    };

    struct TouchEvent
    {
      uint8_t page;
      uint8_t component;
      bool pressed;
    };

    HardwareSerial *serial = nullptr;
    QueueHandle_t commandQueue = nullptr;
    QueueHandle_t eventQueue = nullptr;
    TouchHandler touchHandler = nullptr;

    // Receive state, only touched by the display task.
    uint8_t frame[16];
    size_t frameLength = 0;
    uint8_t terminatorCount = 0;
    bool frameOverflow = false;

    void writeCommand(const Command &command)
    {
      ESP_LOGD(TAG, "-> %s", command.text);
      serial->write(reinterpret_cast<const uint8_t *>(command.text), strlen(command.text));
      serial->write(TERMINATOR);
      serial->write(TERMINATOR);
      serial->write(TERMINATOR);
    }

    void handleFrame()
    {
#if CORE_DEBUG_LEVEL >= ARDUHAL_LOG_LEVEL_DEBUG
      char hex[3 * sizeof(frame) + 1] = "";
      for (size_t i = 0; i < frameLength; i++)
      {
        snprintf(hex + 3 * i, 4, "%02X ", frame[i]);
      }
      ESP_LOGD(TAG, "<- %s", hex);
#endif
      if (frameLength == 4 && frame[0] == TOUCH_EVENT)
      {
        TouchEvent event = {frame[1], frame[2], frame[3] == 1};
        if (xQueueSend(eventQueue, &event, 0) != pdTRUE)
        {
          ESP_LOGW(TAG, "Touch event dropped, queue full");
        }
      }
      // Other frames (startup, sleep/wake notifications, return codes) are ignored.
    }

    void appendToFrame(uint8_t value)
    {
      if (frameLength < sizeof(frame))
      {
        frame[frameLength++] = value;
      }
      else
      {
        frameOverflow = true;
      }
    }

    void readIncoming()
    {
      while (serial->available() > 0)
      {
        uint8_t value = serial->read();
        if (value == TERMINATOR)
        {
          if (++terminatorCount == 3)
          {
            if (!frameOverflow)
            {
              handleFrame();
            }
            else
            {
              ESP_LOGW(TAG, "Oversized frame ignored");
            }
            frameLength = 0;
            terminatorCount = 0;
            frameOverflow = false;
          }
          continue;
        }
        // Fewer than three 0xFF in a row: they were data bytes.
        for (; terminatorCount > 0; terminatorCount--)
        {
          appendToFrame(TERMINATOR);
        }
        appendToFrame(value);
      }
    }

    void displayTask(void *)
    {
      Command command;
      for (;;)
      {
        if (xQueueReceive(commandQueue, &command, IDLE_POLL) == pdTRUE)
        {
          writeCommand(command);
        }
        readIncoming();
      }
    }

    bool enqueue(const Command &command)
    {
      if (commandQueue == nullptr)
      {
        ESP_LOGW(TAG, "Command sent before begin(): %s", command.text);
        return false;
      }
      if (xQueueSend(commandQueue, &command, ENQUEUE_TIMEOUT) != pdTRUE)
      {
        ESP_LOGW(TAG, "Command dropped, queue full: %s", command.text);
        return false;
      }
      return true;
    }
  }

  void begin(HardwareSerial &port, uint32_t baud, int8_t rxPin, int8_t txPin)
  {
    serial = &port;
    serial->begin(baud, SERIAL_8N1, rxPin, txPin);

    commandQueue = xQueueCreate(COMMAND_QUEUE_LENGTH, sizeof(Command));
    eventQueue = xQueueCreate(EVENT_QUEUE_LENGTH, sizeof(TouchEvent));

    // Below the drop/flash/camera tasks (priority 5): the display must never
    // delay the shooting sequence.
    xTaskCreatePinnedToCore(displayTask, "nextion", 4096, nullptr, 3, nullptr, tskNO_AFFINITY);

    sendCommand("");       // flush whatever the display received before
    sendCommand("bkcmd=0"); // no return codes: nothing waits for them
    sendCommand("page 0");
  }

  bool sendCommand(const char *text)
  {
    Command command;
    size_t length = strlen(text);
    if (length > MAX_COMMAND_LENGTH)
    {
      ESP_LOGW(TAG, "Command too long (%u bytes): %s", (unsigned)length, text);
      return false;
    }
    memcpy(command.text, text, length + 1);
    return enqueue(command);
  }

  bool setNumber(const char *object, int32_t value)
  {
    Command command;
    int length = snprintf(command.text, sizeof(command.text), "%s.val=%ld", object, (long)value);
    if (length < 0 || length > (int)MAX_COMMAND_LENGTH)
    {
      ESP_LOGW(TAG, "Object name too long: %s", object);
      return false;
    }
    return enqueue(command);
  }

  bool setText(const char *object, const char *text)
  {
    Command command;
    int length = snprintf(command.text, sizeof(command.text), "%s.txt=\"", object);
    const char *c = text;
    // Each character takes at most 2 bytes (escaped), plus the closing quote.
    for (; *c != '\0' && length >= 0 && length <= (int)MAX_COMMAND_LENGTH - 3; c++)
    {
      if (*c == '"' || *c == '\\')
      {
        command.text[length++] = '\\';
      }
      command.text[length++] = *c;
    }
    if (*c != '\0' || length < 0)
    {
      ESP_LOGW(TAG, "Text too long for %s", object);
      return false;
    }
    command.text[length++] = '"';
    command.text[length] = '\0';
    return enqueue(command);
  }

  void onTouch(TouchHandler handler)
  {
    touchHandler = handler;
  }

  void processEvents()
  {
    if (eventQueue == nullptr)
    {
      return;
    }
    TouchEvent event;
    while (xQueueReceive(eventQueue, &event, 0) == pdTRUE)
    {
      if (touchHandler != nullptr)
      {
        touchHandler(event.page, event.component, event.pressed);
      }
    }
  }
}
