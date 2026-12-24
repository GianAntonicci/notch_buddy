#pragma once

#include <stdint.h>

struct BatteryReading {
  bool hasBattery = false;
  uint16_t voltageMv = 0;
  uint8_t percent = 0;
  bool isLow = false;
};

class BatteryService {
 public:
  void begin(int8_t adcPin, float dividerRatio, uint16_t lowSleepMv);
  BatteryReading read();
  bool pollUsbConnected(uint32_t nowMs);
  bool isUsbHostConnected() const { return _usbHostConnected; }
  bool isExternalPower(const BatteryReading& reading) const;
  bool shouldEnterDeepSleep() const { return _consecutiveLowCount >= 3; }

 private:
  static uint8_t voltageToPercent(uint16_t voltageMv);

  int8_t _adcPin = -1;
  float _dividerRatio = 3.0f;
  uint16_t _lowSleepMv = 3300;
  uint8_t _consecutiveLowCount = 0;
  uint32_t _lastSofFrame = 0;
  uint32_t _lastSofChangedMs = 0;
  bool _sofInitialized = false;
  bool _usbHostConnected = false;
};
