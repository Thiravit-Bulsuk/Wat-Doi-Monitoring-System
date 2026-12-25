#ifndef WATER_LEVEL_FILTER_H
#define WATER_LEVEL_FILTER_H

#include <Arduino.h>
#include <math.h>

// Anti-spike filter for water level nodes (same logic as ThamYai / RongPui).
// 1. agreedDistance(): 3 readings, at least 2 must agree within WATER_AGREE_CM.
// 2. applyWaterFilter(): a new reading must be close to the recent history, otherwise it is held.

const int WATER_REFILL_THRESHOLD = 3;  // readings needed before a refill is trusted
const int WATER_HISTORY_SIZE = 5;      // accepted readings kept for trend and mean
const float WATER_AGREE_CM = 5.0;      // readings within this distance agree
const float WATER_JUMP_CM = 10.0;      // a reading further than this from the trend is rejected
const int WATER_MAX_REJECTS = 6;       // this many rejects in a row = the level really changed

// State of one tank. Declare it as RTC_DATA_ATTR so it survives a software restart.
struct WaterFilter {
  float lastValidDistance;
  bool isTankEmpty;
  int refillCount;
  float history[WATER_HISTORY_SIZE];
  int historyCount;
  int rejectCount;
  uint8_t lastPercentage;
};

inline float waterHistoryMedian(const WaterFilter &f) {
  float tmp[WATER_HISTORY_SIZE];
  for (int i = 0; i < f.historyCount; i++) tmp[i] = f.history[i];
  for (int i = 1; i < f.historyCount; i++) {
    float key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > key) {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = key;
  }
  return tmp[f.historyCount / 2];
}

inline float waterHistoryMean(const WaterFilter &f) {
  float sum = 0;
  for (int i = 0; i < f.historyCount; i++) sum += f.history[i];
  return sum / f.historyCount;
}

inline void waterPushHistory(WaterFilter &f, float distance) {
  if (f.historyCount == WATER_HISTORY_SIZE) {
    for (int i = 1; i < WATER_HISTORY_SIZE; i++) f.history[i - 1] = f.history[i];
    f.historyCount--;
  }
  f.history[f.historyCount++] = distance;
}

// Set a value directly (used for forced full/overflow readings) and start a new history.
inline void waterReset(WaterFilter &f, float distance) {
  f.historyCount = 0;
  f.rejectCount = 0;
  waterPushHistory(f, distance);
  f.lastValidDistance = distance;
  f.isTankEmpty = false;
  f.refillCount = 0;
}

// Returns the average of the first reading that at least 2 readings agree with, or -1 if none does.
inline float agreedDistance(const float readings[], int count) {
  for (int i = 0; i < count; i++) {
    if (readings[i] < 0) continue;
    float sum = 0;
    int agree = 0;
    for (int j = 0; j < count; j++) {
      if (readings[j] >= 0 && fabs(readings[j] - readings[i]) <= WATER_AGREE_CM) {
        sum += readings[j];
        agree++;
      }
    }
    if (agree >= 2) return sum / agree;
  }
  return -1.0;
}

// distance < 0 means the measurement failed. errorMarginCm: if the last valid level was
// within this distance of the empty mark, a failed reading is reported as empty (0%).
inline uint8_t applyWaterFilter(WaterFilter &f, float distance, int fullCm, int emptyCm,
                                float errorMarginCm = 20.0f) {
  uint8_t percentage = 0;

  if (distance < 0) {
    Serial.println("Result: Error (-1)");
    if (f.lastValidDistance > (emptyCm - errorMarginCm)) {
      f.isTankEmpty = true;
      percentage = 0;
    } else {
      percentage = f.lastPercentage;
    }
    f.refillCount = 0;
  } else if (f.isTankEmpty) {
    f.refillCount++;
    if (f.refillCount >= WATER_REFILL_THRESHOLD) {
      Serial.println("Refill Confirmed!");
      waterReset(f, distance);
      long calc = map((long)f.lastValidDistance, fullCm, emptyCm, 100, 0);
      percentage = (uint8_t)constrain(calc, 0, 100);
    } else {
      Serial.println("Waiting for refill confirmation...");
      percentage = 0;
    }
  } else if (f.historyCount == 0 || fabs(distance - waterHistoryMedian(f)) <= WATER_JUMP_CM ||
             f.rejectCount >= WATER_MAX_REJECTS) {
    if (f.rejectCount >= WATER_MAX_REJECTS) {
      Serial.println("Level moved for several cycles. Re-baselining.");
      f.historyCount = 0;
    }
    f.rejectCount = 0;
    waterPushHistory(f, distance);
    f.lastValidDistance = waterHistoryMean(f);
    long calc = map((long)f.lastValidDistance, fullCm, emptyCm, 100, 0);
    percentage = (uint8_t)constrain(calc, 0, 100);
    f.refillCount = 0;
  } else {
    f.rejectCount++;
    Serial.println("Reading far from trend. Holding last value.");
    percentage = f.lastPercentage;
    f.refillCount = 0;
  }

  f.lastPercentage = percentage;
  return percentage;
}

#endif
