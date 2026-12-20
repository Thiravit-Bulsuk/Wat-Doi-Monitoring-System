// Simple ultrasonic distance test for ThamYai pins, shown on OLED every 1 second.
#include "NodeConfig.h"
#include <Arduino.h>
#include <HT_SSD1306Wire.h>
#include <Wire.h>

#define TRIGGER_PIN 6
#define ECHO_PIN 7
#define PRG_BUTTON 0
#define Vext_PIN 36
// Relay in the charging line. Set the levels to match the relay module (swap them if it is active-low).
#define CHARGE_RELAY_PIN 4
#define CHARGE_ON_LEVEL HIGH
#define CHARGE_OFF_LEVEL LOW
#define MEASURE_INTERVAL_MS 15000
#define CHARGE_CUT_SETTLE_MS 1000
#define READINGS_PER_CYCLE 3
#define READING_GAP_MS 3000

static SSD1306Wire display(0x3c, 500000, SDA_OLED, SCL_OLED, GEOMETRY_128_64, RST_OLED);

void setup() {
  Serial.begin(115200);
  pinMode(TRIGGER_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  digitalWrite(TRIGGER_PIN, LOW);

  pinMode(CHARGE_RELAY_PIN, OUTPUT);
  digitalWrite(CHARGE_RELAY_PIN, CHARGE_ON_LEVEL); // charging allowed by default

  pinMode(Vext_PIN, OUTPUT);
  digitalWrite(Vext_PIN, LOW); // Vext ON powers the OLED
  delay(50);
  display.init();
  display.displayOn();
  display.setTextAlignment(TEXT_ALIGN_LEFT);
  display.setFont(ArialMT_Plain_16);
}

// One ultrasonic ping. Returns the echo time in microseconds (0 on timeout).
long pingDuration() {
  digitalWrite(TRIGGER_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIGGER_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIGGER_PIN, LOW);
  return pulseIn(ECHO_PIN, HIGH, 40000); // 40 ms timeout
}

void loop() {
  // Cut the charging line and wait for the rail to settle before the first reading.
  digitalWrite(CHARGE_RELAY_PIN, CHARGE_OFF_LEVEL);
  delay(CHARGE_CUT_SETTLE_MS);

  long durations[READINGS_PER_CYCLE];
  for (int i = 0; i < READINGS_PER_CYCLE; i++) {
    if (i > 0) delay(READING_GAP_MS);
    durations[i] = pingDuration();
    float distanceCm = durations[i] * 0.0343 / 2.0;
    Serial.printf("reading %d/%d: duration=%ld us distance=%.1f cm\n", i + 1,
                  READINGS_PER_CYCLE, durations[i], distanceCm);
  }

  // Show all readings from this cycle, still with the charge cut.
  display.clear();
  display.setFont(ArialMT_Plain_10);
  display.drawString(0, 0, "ThamYai test (charge cut)");
  for (int i = 0; i < READINGS_PER_CYCLE; i++) {
    String line = String(i + 1) + ": ";
    if (durations[i] == 0) {
      line += "No echo";
    } else {
      line += String(durations[i] * 0.0343 / 2.0, 1) + " cm (" + String(durations[i]) + " us)";
    }
    display.drawString(0, 14 + i * 14, line);
  }
  display.display();

  digitalWrite(CHARGE_RELAY_PIN, CHARGE_ON_LEVEL);
  delay(MEASURE_INTERVAL_MS);
}

