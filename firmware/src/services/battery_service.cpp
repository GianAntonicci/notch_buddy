#include "services/battery_service.h"

#include <Arduino.h>
#include <math.h>

namespace {

constexpr uint8_t kAdcSamples = 8;
constexpr uint16_t kMinValidBatteryMv = 2500;
constexpr uint16_t kMaxValidBatteryMv = 4600;

struct VoltagePoint {
  uint16_t mv;
  uint8_t pct;
};

constexpr VoltagePoint kLipoCurve[] = {
    {4200, 100},
    {4000, 80},
    {3850, 60},
    {3750, 40},
    {3650, 20},
    {3500, 5},
    {3300, 0},
};

}  // namespace

void BatteryService::begin(int8_t adcPin,
                           float dividerRatio,
                           uint16_t lowSleepMv) {
  _adcPin = adcPin;
  _dividerRatio = (dividerRatio > 0.1f) ? dividerRatio : 2.0f;
  _lowSleepMv = lowSleepMv;
  _consecutiveLowCount = 0;

  if (_adcPin >= 0) {
    analogReadResolution(12);
    analogSetPinAttenuation(_adcPin, ADC_11db);
  }
}

uint8_t BatteryService::voltageToPercent(uint16_t voltageMv) {
  if (voltageMv >= kLipoCurve[0].mv) {
    return 100;
  }
  constexpr size_t kCount = sizeof(kLipoCurve) / sizeof(kLipoCurve[0]);
  if (voltageMv <= kLipoCurve[kCount - 1].mv) {
    return 0;
  }

  for (size_t i = 0; i + 1 < kCount; ++i) {
    const VoltagePoint high = kLipoCurve[i];
    const VoltagePoint low = kLipoCurve[i + 1];
    if (voltageMv <= high.mv && voltageMv >= low.mv) {
      const uint32_t spanMv = high.mv - low.mv;
      const uint32_t spanPct = high.pct - low.pct;
      const uint32_t offsetMv = voltageMv - low.mv;
      return static_cast<uint8_t>(low.pct + (offsetMv * spanPct) / spanMv);
    }
  }
  return 0;
}

BatteryReading BatteryService::read() {
  BatteryReading result;
  if (_adcPin < 0) {
    _consecutiveLowCount = 0;
    return result;
  }

  uint32_t sumMv = 0;
  for (uint8_t i = 0; i < kAdcSamples; ++i) {
    sumMv += analogReadMilliVolts(_adcPin);
  }
  const float avgPinMv = static_cast<float>(sumMv) / kAdcSamples;
  const float batteryMv = roundf(avgPinMv * _dividerRatio);

  if (batteryMv < 0.0f || batteryMv > 65535.0f) {
    _consecutiveLowCount = 0;
    return result;
  }

  result.voltageMv = static_cast<uint16_t>(batteryMv);
  result.hasBattery = (result.voltageMv >= kMinValidBatteryMv &&
                       result.voltageMv <= kMaxValidBatteryMv);

  if (!result.hasBattery) {
    _consecutiveLowCount = 0;
    return result;
  }

  result.percent = voltageToPercent(result.voltageMv);
  result.isLow = (_lowSleepMv > 0 && result.voltageMv <= _lowSleepMv);

  if (result.isLow) {
    if (_consecutiveLowCount < 255) {
      ++_consecutiveLowCount;
    }
  } else {
    _consecutiveLowCount = 0;
  }

  return result;
}
