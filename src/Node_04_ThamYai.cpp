// Data Node 3 (ThamYai)
#include "NodeConfig.h"
#include <Arduino.h>
#include <HT_SSD1306Wire.h>
#include <ProgramLT_Definitions.h>
#include <SPI.h>
#include <SX126XLT.h>
#include <Wire.h>
#include <esp_sleep.h> // เรียกใช้ Library สำหรับ Deep Sleep

// Define LoRa settings
#define LORA_DEVICE DEVICE_SX1262
#define NSS 8
#define NRESET 12
#define RFBUSY 13
#define DIO1 14

// Define sensor pin
#define TRIGGER_PIN 6
#define ECHO_PIN 7
// Relay in the charging line: cut charging while measuring so charger noise does not corrupt the echo.
#define CHARGE_RELAY_PIN 4
#define CHARGE_ON_LEVEL HIGH
#define CHARGE_OFF_LEVEL LOW

// Define Tank Constants (Calibration)
const int TANK_FULL_CM = 42;
const int TANK_EMPTY_CM = 700; // ความสูงจริงของแทงก์ (เซ็นเซอร์ถึงก้นแทงก์ 7 เมตร)
const int SENSOR_LIMIT_CM =
    400; // ระยะสูงสุดที่ทดสอบกับ hardware แล้ววัดได้เสถียร (4 เมตร)

const uint32_t Frequency = 923000000; // Frequency of transmissions
const uint32_t Offset = 0; // Offset frequency for calibration purposes

const uint8_t Bandwidth = LORA_BW_125;     // LoRa bandwidth
const uint8_t SpreadingFactor = LORA_SF12; // LoRa spreading factor
const uint8_t CodeRate = LORA_CR_4_5;      // LoRa coding rate
const uint8_t Optimisation = LDRO_AUTO;    // Low data rate optimisation setting

const int8_t TXpower = 14; // ปรับความแรงสูงสุด (22 dBm) เนื่องจากอยู่ไกลมาก

#define MESSAGE_TYPE 1
#define REPEATER_NODE 101
#define AUTO_RESET_INTERVAL_MS                                                 \
  43200000UL // 12 ชั่วโมง ป้องกัน heap fragmentation สะสมจากการรันต่อเนื่องเป็นเวลานาน

SX126XLT LT;

// Initialize OLED Display and Button
static SSD1306Wire display(0x3c, 500000, SDA_OLED, SCL_OLED, GEOMETRY_128_64,
                           RST_OLED);
#define PRG_BUTTON 0

void VextON() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, LOW); // Active LOW เพื่อเปิดไฟ
  Serial.println("Vext ON");
}

void VextOFF() {
  pinMode(Vext, OUTPUT);
  digitalWrite(Vext, HIGH); // Active LOW (HIGH = OFF)
  Serial.println("Vext OFF");
}

// ตัวแปรสำหรับ Logic ใหม่ (Layer 2: Sanity Check)
RTC_DATA_ATTR float lastValidDistance =
    TANK_FULL_CM; // ใช้ RTC_DATA_ATTR เพื่อจำค่าตอน Deep Sleep
RTC_DATA_ATTR bool isTankEmpty = false;
RTC_DATA_ATTR int refillConfirmationCount = 0;
const int REFILL_THRESHOLD = 3; // ต้องอ่านค่าได้กี่ครั้งถึงจะเชื่อว่าน้ำมาจริง

const int HISTORY_SIZE = 5;   // จำนวนค่าที่ยอมรับแล้วล่าสุด ใช้เป็นแนวโน้มและค่าเกลี่ย
const float JUMP_CM = 10.0;   // ค่าที่ห่างจากแนวโน้มเกินนี้ถือว่าผิดสังเกต
const int MAX_REJECTS = 6;    // ปฏิเสธติดกันเกินนี้ = ระดับเปลี่ยนจริง รับค่าใหม่เป็นฐานใหม่
RTC_DATA_ATTR float distHistory[HISTORY_SIZE];
RTC_DATA_ATTR int distHistoryCount = 0;
RTC_DATA_ATTR int rejectCount = 0;

float historyMedian() {
  float tmp[HISTORY_SIZE];
  for (int i = 0; i < distHistoryCount; i++) tmp[i] = distHistory[i];
  for (int i = 1; i < distHistoryCount; i++) {
    float key = tmp[i];
    int j = i - 1;
    while (j >= 0 && tmp[j] > key) {
      tmp[j + 1] = tmp[j];
      j--;
    }
    tmp[j + 1] = key;
  }
  return tmp[distHistoryCount / 2];
}

float historyMean() {
  float sum = 0;
  for (int i = 0; i < distHistoryCount; i++) sum += distHistory[i];
  return sum / distHistoryCount;
}

void pushHistory(float d) {
  if (distHistoryCount == HISTORY_SIZE) {
    for (int i = 1; i < HISTORY_SIZE; i++) distHistory[i - 1] = distHistory[i];
    distHistoryCount--;
  }
  distHistory[distHistoryCount++] = d;
}

RTC_DATA_ATTR uint8_t lastPercentage =
    100; // ใช้ RTC_DATA_ATTR เพื่อจำค่าตอน Deep Sleep
RTC_DATA_ATTR bool hasSentInitialZero =
    false; // ส่ง 0% ครั้งแรกเมื่อยังไม่มีประวัติ (ป้องกัน Comm Error)

// Forward declaration
float readDistance(bool enforceSensorLimit = true);
void ButtonTask(void *parameter);

// Function to initialize LoRa module
bool initLoRa() {
  if (!LT.begin(NSS, NRESET, RFBUSY, DIO1, LORA_DEVICE)) {
    Serial.println("LoRa init failed!");
    return false;
  }
  Serial.println("LoRa init succeeded.");
  return true;
}

// Function to display status on OLED when button is pressed
void showStatus() {
  Serial.println("Button Pressed: Showing Status");

  // 1) Power down the OLED before measuring distance.
  display.displayOff();
  VextOFF();

  // 2) Measure depth. The sensor runs from the stable 5 V supply.
  float d = readDistance(false);
  Serial.print("Manual Read Distance: ");
  Serial.println(d);

  // 3) Power the OLED (Vext) and show the results on screen.
  VextON();
  delay(50);
  display.init();
  display.displayOn();
  display.clear();
  display.setTextAlignment(TEXT_ALIGN_CENTER);
  display.setFont(ArialMT_Plain_16);
  display.drawString(64, 0, "Node 4: ThamYai");

  // แสดงสถานะระดับน้ำ และระยะทาง (เมตร)
  if (d < 0) {
    display.drawString(64, 20, "Error");
  } else {
    long calc_percentage = map(d, TANK_FULL_CM, TANK_EMPTY_CM, 100, 0);
    calc_percentage = constrain(calc_percentage, 0, 100);
    uint8_t percentage = (uint8_t)calc_percentage;
    lastPercentage = percentage;
    
    float dist_m = d / 100.0; // แปลงเซนติเมตรเป็นเมตร
    
    // แสดงผลเปอร์เซ็นต์ร่วมกับระยะทาง เช่น "85% (1.25m)"
    display.drawString(64, 20, String(percentage) + "% (" + String(dist_m, 2) + "m)");
  }

  display.setFont(ArialMT_Plain_10); // กลับไปใช้ Font เล็กสำหรับข้อความสถานะ
  display.drawString(64, 55, "System Working"); // แสดง System Working ด้านล่างสุด
  display.display();
  delay(10000); // Show for 10 seconds
  display.clear();
  display.display();
  display.displayOff();
  VextOFF();
}

// Smart delay function that checks for button press
void smartDelay(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    if (digitalRead(PRG_BUTTON) == LOW) { // Button pressed (Active Low)
      showStatus();
      while (digitalRead(PRG_BUTTON) == LOW)
        delay(10); // Wait for release
    }
    delay(50);
  }
}

// Function to read distance from sensor with timeout
float readDistance(bool enforceSensorLimit) {
  // Layer 1: Density-based Selection
  const int BURST_COUNT = 20;      // อ่าน 20 ครั้ง
  const int MAX_RETRIES = 3;       // ลองใหม่ได้ 3 รอบถ้าผลไม่ชัดเจน
  const float CLUSTER_RANGE = 5.0; // ระยะห่างที่ถือว่าเป็นกลุ่มเดียวกัน (cm)
  const int MIN_CLUSTER_SIZE = 5;  // ต้องเกาะกลุ่มกันอย่างน้อย 5 ค่า

  Serial.println("Start reading distance (Density-based)...");

  for (int retry = 0; retry < MAX_RETRIES; retry++) {
    float validReadings[BURST_COUNT];
    int validCount = 0;
    int errorCount = 0;

    // 1. Burst Sampling
    for (int i = 0; i < BURST_COUNT; i++) {
      digitalWrite(TRIGGER_PIN, LOW);
      delayMicroseconds(2);
      digitalWrite(TRIGGER_PIN, HIGH);
      delayMicroseconds(10);
      digitalWrite(TRIGGER_PIN, LOW);

      long duration = pulseIn(ECHO_PIN, HIGH, 40000); // 40ms timeout
      float dist = (duration * 0.0343) / 2;

      // กรอง Noise ระยะสั้น (<25cm) หรือไกลเกินขีดจำกัด (400cm) หรือ Timeout (0) ให้เป็น
      // Error
      if (duration == 0 || dist < 25.0 ||
          (enforceSensorLimit && dist > SENSOR_LIMIT_CM)) {
        errorCount++;
      } else {
        validReadings[validCount++] = dist;
      }
      delay(80); // หน่วงเวลาเล็กน้อยระหว่างยิง
    }

    // 2. Analysis (ถ้า Error เยอะเกินไป และ Valid น้อยกว่าขั้นต่ำ)
    if (validCount < MIN_CLUSTER_SIZE) {
      Serial.print("Retry ");
      Serial.print(retry + 1);
      Serial.println(": Too many errors or not enough valid data.");
      if (retry == MAX_RETRIES - 1)
        return -1.0; // ยอมแพ้
      continue;      // ลองใหม่
    }

    // Sort valid readings (Bubble Sort)
    for (int i = 0; i < validCount - 1; i++) {
      for (int j = 0; j < validCount - i - 1; j++) {
        if (validReadings[j] > validReadings[j + 1]) {
          float temp = validReadings[j];
          validReadings[j] = validReadings[j + 1];
          validReadings[j + 1] = temp;
        }
      }
    }

    // Find Best Cluster (Density)
    int bestClusterSize = 0;
    float bestClusterAvg = 0;

    for (int i = 0; i < validCount; i++) {
      int count = 0;
      float sum = 0;
      for (int j = i; j < validCount; j++) {
        if (validReadings[j] - validReadings[i] <= CLUSTER_RANGE) {
          count++;
          sum += validReadings[j];
        } else {
          break; // หลุดช่วงแล้ว หยุดเช็ค
        }
      }
      if (count > bestClusterSize) {
        bestClusterSize = count;
        bestClusterAvg = sum / count;
      }
    }

    Serial.print("Retry ");
    Serial.print(retry + 1);
    Serial.print(" -> Error: ");
    Serial.print(errorCount);
    Serial.print(", ClusterSize: ");
    Serial.print(bestClusterSize);
    Serial.print(", Avg: ");
    Serial.println(bestClusterAvg);

    // 3. Decision
    // กลุ่มตัวเลขต้องมีขนาดใหญ่พอ และ ต้องชนะ Error (หรือสูสี)
    if (bestClusterSize >= MIN_CLUSTER_SIZE) {
      if (bestClusterSize >= errorCount) {
        return bestClusterAvg; // เชื่อมั่นในกลุ่มตัวเลข
      } else {
        Serial.println(" -> Error count dominates. Retrying...");
      }
    } else {
      Serial.println(" -> Cluster too small. Retrying...");
    }
  }

  return -1.0; // ถ้าลองครบแล้วยังไม่ได้ผล ให้คืนค่า Error
}

// One set of pings. The median of the valid echoes is used, so a single noisy echo cannot win.
float readOnce() {
  const int PINGS = 5;
  float valid[PINGS];
  int count = 0;
  for (int i = 0; i < PINGS; i++) {
    digitalWrite(TRIGGER_PIN, LOW);
    delayMicroseconds(2);
    digitalWrite(TRIGGER_PIN, HIGH);
    delayMicroseconds(10);
    digitalWrite(TRIGGER_PIN, LOW);
    long duration = pulseIn(ECHO_PIN, HIGH, 40000);
    float dist = (duration * 0.0343) / 2;
    if (duration != 0 && dist >= 25.0 && dist <= SENSOR_LIMIT_CM) {
      valid[count++] = dist;
    }
    delay(80);
  }
  if (count < 3) return -1.0;
  for (int i = 1; i < count; i++) { // insertion sort
    float key = valid[i];
    int j = i - 1;
    while (j >= 0 && valid[j] > key) {
      valid[j + 1] = valid[j];
      j--;
    }
    valid[j + 1] = key;
  }
  return valid[count / 2];
}

// Clock from the master (seconds since midnight, Bangkok time). -1 = unknown.
float clockSecondOfDay = -1.0f;
unsigned long clockSetMillis = 0;

// Charging is cut only 06:00-18:00. Without a known time, charging is never cut.
bool isChargeCutWindow() {
  if (clockSecondOfDay < 0) return false;
  unsigned long elapsed = (millis() - clockSetMillis) / 1000;
  long now = ((long)clockSecondOfDay + (long)elapsed) % 86400;
  return now >= 6 * 3600 && now < 18 * 3600;
}

// Cut the charging relay, wait for the charger noise to settle, then take 3 readings.
// A reading is accepted only when at least 2 of the 3 agree within 5 cm.
// Charging is restored before returning.
float measureWithChargeCut() {
  const uint32_t CHARGE_CUT_SETTLE_MS = 1000;
  const int READINGS = 3;
  const float AGREE_CM = 5.0;

  bool cut = isChargeCutWindow();
  if (cut) {
    digitalWrite(CHARGE_RELAY_PIN, CHARGE_OFF_LEVEL);
    delay(CHARGE_CUT_SETTLE_MS);
  }

  float readings[READINGS];
  for (int i = 0; i < READINGS; i++) {
    readings[i] = readOnce();
    Serial.printf("Reading %d (charge %s): %.1f cm\n", i + 1, cut ? "cut" : "on", readings[i]);
  }

  if (cut) digitalWrite(CHARGE_RELAY_PIN, CHARGE_ON_LEVEL);

  for (int i = 0; i < READINGS; i++) {
    if (readings[i] < 0) continue;
    float sum = 0;
    int agree = 0;
    for (int j = 0; j < READINGS; j++) {
      if (readings[j] >= 0 && fabs(readings[j] - readings[i]) <= AGREE_CM) {
        sum += readings[j];
        agree++;
      }
    }
    if (agree >= 2) return sum / agree;
  }
  Serial.println("Charge-cut: no two readings agree. Reporting error.");
  return -1.0;
}

// Function to measure water level and compute percentage
uint8_t measureAndCalculatePercentage() {
  float distance = measureWithChargeCut();

  uint8_t percentage = 0;

  // Layer 2: Sanity Check & History
  if (distance < 0) {
    Serial.println("Result: Error (-1)");
    if (isTankEmpty) {
      Serial.println("Previously marked empty — keep sending 0%.");
      percentage = 0;
    } else if (!hasSentInitialZero && lastValidDistance == TANK_FULL_CM) {
      Serial.println("No history and first read error. Sending initial 0%.");
      isTankEmpty = true;
      percentage = 0;
      hasSentInitialZero = true;
    } else if (lastValidDistance > (SENSOR_LIMIT_CM - 30)) {
      Serial.println("Water below sensor range (> 2.8m). Reporting 0%.");
      isTankEmpty = true;
      percentage = 0;
    } else {
      Serial.println("History says Full. Using last valid percentage.");
      percentage = lastPercentage;
    }
    refillConfirmationCount = 0;
  } else {
    Serial.print("Result: Valid (");
    Serial.print(distance);
    Serial.println(" cm)");

    if (isTankEmpty) {
      refillConfirmationCount++;
      Serial.print("Potential Refill Detected. Count: ");
      Serial.println(refillConfirmationCount);

      if (refillConfirmationCount >= REFILL_THRESHOLD) {
        Serial.println("Refill Confirmed!");
        isTankEmpty = false;
        lastValidDistance = distance;
        distHistoryCount = 0;
        rejectCount = 0;
        pushHistory(distance);
        long calc_percentage =
            map(lastValidDistance, TANK_FULL_CM, TANK_EMPTY_CM, 100, 0);
        percentage = (uint8_t)constrain(calc_percentage, 0, 100);
        refillConfirmationCount = 0;
      } else {
        Serial.println("Waiting for confirmation...");
        percentage = 0;
      }
    } else {
      if (distHistoryCount == 0 || fabs(distance - historyMedian()) <= JUMP_CM || rejectCount >= MAX_REJECTS) {
        if (rejectCount >= MAX_REJECTS) {
          Serial.println("Level moved for several cycles. Re-baselining to new readings.");
          distHistoryCount = 0;
        }
        rejectCount = 0;
        pushHistory(distance);
        lastValidDistance = historyMean();
        long calc_percentage = map((long)lastValidDistance, TANK_FULL_CM, TANK_EMPTY_CM, 100, 0);
        percentage = (uint8_t)constrain(calc_percentage, 0, 100);
      } else {
        rejectCount++;
        Serial.println("Reading far from trend. Sending last value, re-measure next cycle.");
        percentage = lastPercentage;
      }
      refillConfirmationCount = 0;
    }
  }

  lastPercentage = percentage;
  return percentage;
}

// Function to send data
uint8_t sendData(uint8_t MessageType, uint8_t RepeaterNode, uint8_t tankID,
                 uint8_t percentage) {
  LoRaPacket packet;
  packet.messageType = MessageType;
  packet.receiverID = RepeaterNode;
  packet.senderID = tankID;
  packet.sourceNodeID = tankID;
  packet.value = percentage;
  packet.battery = 0; // ไม่ได้วัดแบตเตอรี่บนบอร์ดนี้แล้ว

  uint8_t txBuffer[sizeof(LoRaPacket)];
  memcpy(txBuffer, &packet, sizeof(LoRaPacket));

  Serial.printf("Sending Data: TankID=%d, %=%d\n", tankID, percentage);

  LT.startWriteSXBuffer(0);
  for (int i = 0; i < sizeof(LoRaPacket); i++) {
    LT.writeUint8(txBuffer[i]);
  }
  uint8_t len = LT.endWriteSXBuffer();

  return LT.transmitSXBuffer(0, (len + 2), 5000, TXpower, WAIT_TX);
}

void setup() {
  Serial.begin(115200);
  Serial.println("Data Node 4 (ThamYai) - Polling Mode Initializing...");

  SPI.begin();
  delay(500);

  pinMode(TRIGGER_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(CHARGE_RELAY_PIN, OUTPUT);
  digitalWrite(CHARGE_RELAY_PIN, CHARGE_ON_LEVEL); // charging allowed by default
  pinMode(PRG_BUTTON, INPUT_PULLUP);

  VextOFF();

  if (!initLoRa()) {
    Serial.println("Critical Error: LoRa initialization failed.");
    while (1)
      ;
  }

  LT.setupLoRa(Frequency, Offset, SpreadingFactor, Bandwidth, CodeRate,
               Optimisation);
  Serial.println("LoRa setup complete. Listening for poll requests...");

  xTaskCreate(ButtonTask, "ButtonTask", 4096, NULL, 1, NULL);
}

// Task แยกต่างหากจาก loop() เพื่อให้ปุ่มกดตอบสนองได้แม้ขณะ loop() จะติดอยู่ใน
// receiveSXBuffer(WAIT_RX)
void ButtonTask(void *parameter) {
  for (;;) {
    if (digitalRead(PRG_BUTTON) == LOW) {
      showStatus();
      while (digitalRead(PRG_BUTTON) == LOW)
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
    vTaskDelay(50 / portTICK_PERIOD_MS);
  }
}

void loop() {
  if (millis() >= AUTO_RESET_INTERVAL_MS) {
    Serial.println("Auto-reset: 12h uptime reached, restarting...");
    ESP.restart();
  }

  // Listen for Master poll requests
  int packetSize = LT.receiveSXBuffer(0, 0, WAIT_RX);
  if (packetSize > 0) {
    if (packetSize == sizeof(LoRaPacket) ||
        packetSize == (sizeof(LoRaPacket) + 2)) {
      LoRaPacket packet;
      uint8_t rxBuffer[sizeof(LoRaPacket)];

      LT.startReadSXBuffer(0);
      for (int i = 0; i < sizeof(LoRaPacket); i++) {
        rxBuffer[i] = LT.readUint8();
      }
      if (packetSize == (sizeof(LoRaPacket) + 2)) {
        LT.readUint8();
        LT.readUint8();
      }
      LT.endReadSXBuffer();

      memcpy(&packet, rxBuffer, sizeof(LoRaPacket));

      // เช็คเฉพาะ receiverID เพราะ field นี้ถูก Repeater เขียนใหม่ตอน forward เท่านั้น
      if (packet.messageType == MSG_TYPE_POLL_REQ && packet.receiverID == 4) {
        Serial.println("Received POLL_REQ for Node 4 (ThamYai). Measuring...");
        if (packet.battery >= 0) {
          clockSecondOfDay = packet.battery;
          clockSetMillis = millis();
        }
        uint8_t pct = measureAndCalculatePercentage();
        delay(50);
        sendData(MESSAGE_TYPE, REPEATER_NODE, 4, pct);
      }
    } else {
      LT.endReadSXBuffer();
    }
  }
}
