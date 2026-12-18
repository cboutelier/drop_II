#pragma once

#include <Arduino.h>

// Minimal Nextion driver for this project.
//
// One FreeRTOS task owns the display's serial port. Every write goes through a
// queue, so any task (encoder, countdown, loop...) can update the display
// without interleaving bytes on the wire, and without blocking on the UART.
//
// Touch events received from the display are queued as well, and delivered to
// the handler from processEvents(), which is meant to be called from loop().
//
// Protocol reminder: a command is ASCII text followed by 0xFF 0xFF 0xFF.
// A touch event is 0x65 <page> <component id> <1=press|0=release> 0xFF 0xFF 0xFF
// (the "Send Component ID" box must be ticked for the event in the HMI editor).
namespace nextion
{
  using TouchHandler = void (*)(uint8_t page, uint8_t component, bool pressed);

  // Opens the serial port and starts the display task. Pins default to the
  // port's default pins (GPIO16/17 for Serial2).
  void begin(HardwareSerial &port, uint32_t baud, int8_t rxPin = -1, int8_t txPin = -1);

  // Queues a raw command (without the 0xFF terminator).
  // Returns false if the command is too long or the queue stayed full.
  bool sendCommand(const char *command);

  // Queues "<object>.val=<value>".
  bool setNumber(const char *object, int32_t value);

  // Queues <object>.txt="<text>". The text must fit the font of the
  // component (no accents with an ASCII font) and its txt_maxl.
  bool setText(const char *object, const char *text);

  // Sets the handler called by processEvents() for each touch event.
  void onTouch(TouchHandler handler);

  // Delivers the queued touch events to the handler, in the caller's context.
  void processEvents();

  // Small helper so that call sites read like the components of the HMI.
  class Number
  {
  public:
    explicit Number(const char *name) : name_(name) {}
    bool setValue(int32_t value) const { return setNumber(name_, value); }

  private:
    const char *name_;
  };

  class Text
  {
  public:
    explicit Text(const char *name) : name_(name) {}
    bool setText(const char *text) const { return nextion::setText(name_, text); }

  private:
    const char *name_;
  };
}
