// โค้ดทดสอบรีเลย์ปั๊มน้ำของ NongPog (Node 20): สลับ ON/OFF ทุก 3 วินาที และแสดงสถานะบนจอ OLED
// ไม่มี LoRa ใดๆ ใช้ตรวจสายรีเลย์และระดับ Active LOW ก่อนต่อปั๊มจริง
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <HT_SSD1306Wire.h>

#define PUMP_RELAY_PIN 5
#define PUMP_RELAY_ON_LEVEL LOW
#define PUMP_RELAY_OFF_LEVEL HIGH
#define PHASE_MS 3000

static SSD1306Wire display(0x3c, 500000, SDA_OLED, SCL_OLED, GEOMETRY_128_64, RST_OLED);

void VextON() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW); // Active LOW เพื่อเปิดไฟ
}

void showRelayState(bool on, unsigned long cycle) {
  display.clear();
  display.setTextAlignment(TEXT_ALIGN_CENTER);
  display.setFont(ArialMT_Plain_16);
  display.drawString(64, 0, "Pump Relay Test");
  display.setFont(ArialMT_Plain_24);
  display.drawString(64, 22, on ? "ON" : "OFF");
  display.setFont(ArialMT_Plain_10);
  display.drawString(64, 52, "Cycle " + String(cycle) + "  GPIO " + String(PUMP_RELAY_PIN));
  display.display();
}

void setup() {
  Serial.begin(115200);
  Serial.println("NongPog Pump Relay Test Starting...");

  pinMode(PUMP_RELAY_PIN, OUTPUT);
  digitalWrite(PUMP_RELAY_PIN, PUMP_RELAY_OFF_LEVEL);

  VextON();
  delay(50);
  display.init();
  display.displayOn();
  showRelayState(false, 0);
}

void loop() {
  static bool relayOn = false;
  static unsigned long cycle = 0;

  relayOn = !relayOn;
  if (relayOn) cycle++;

  digitalWrite(PUMP_RELAY_PIN, relayOn ? PUMP_RELAY_ON_LEVEL : PUMP_RELAY_OFF_LEVEL);
  Serial.printf("Pump relay %s (cycle %lu)\n", relayOn ? "ON" : "OFF", cycle);
  showRelayState(relayOn, cycle);
  delay(PHASE_MS);
}
