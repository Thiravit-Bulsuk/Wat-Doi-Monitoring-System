# Wat Doi Monitoring System 🌊⚡

ระบบตรวจวัดระดับน้ำในแท็งก์และสถานะอุปกรณ์ป้องกันฟ้าผ่า (SPD) ระยะไกลผ่านเครือข่าย LoRa พร้อมระบบแจ้งเตือนผ่าน LINE Messaging API และเชื่อมต่อแดชบอร์ดผ่าน Secure MQTT (TLS) สำหรับวัดดอย

**เว็บแอป:** https://wat-doi-dashboard-tgtmz75xwa-as.a.run.app

<img src="dashboard/wat-doi-dashboard-qr.png" alt="QR code เว็บแอป" width="180">

**ที่เก็บโค้ด (repository):** https://github.com/Thiravit-Bulsuk/Wat-Doi-Monitoring-System

<img src="docs/repo-qr.png" alt="QR code repository" width="180">

---

## 📋 สารบัญ (Table of Contents)
- [ภาพรวมสถาปัตยกรรมระบบ (System Architecture)](#-ภาพรวมสถาปัตยกรรมระบบ-system-architecture)
- [หลักการทำงานของระบบ Master Polling (Request-Response Protocol)](#-หลักการทำงานของระบบ-master-polling-request-response-protocol)
- [รายการโหนดและฟังก์ชันการทำงาน (Nodes Specification)](#-รายการโหนดและฟังก์ชันการทำงาน-nodes-specification)
- [ฮาร์ดแวร์และการต่อวงจร (Hardware & Pinouts)](#-ฮาร์ดแวร์และการต่อวงจร-hardware--pinouts)
- [โครงสร้างโปรเจกต์ (Project Structure)](#-โครงสร้างโปรเจกต์-project-structure)
- [การตั้งค่าและการคอมไพล์ (Configuration & Build)](#-การตั้งค่าและการคอมไพล์-configuration--build)
- [MQTT Topics & API Specification](#-mqtt-topics--api-specification)
- [แดชบอร์ดเว็บ (Web Dashboard)](#-แดชบอร์ดเว็บ-web-dashboard)
- [การแจ้งเตือนและการกู้คืนสถานะ (Alerts & Recovery Logic)](#-การแจ้งเตือนและการกู้คืนสถานะ-alerts--recovery-logic)
- [เอกสารอ้างอิงด้านแบตเตอรี่และ ADC (Battery / ADC Reference)](#-เอกสารอ้างอิงด้านแบตเตอรี่และ-adc-battery--adc-reference)
- [การแก้ปัญหาเบื้องต้น (Troubleshooting)](#-การแก้ปัญหาเบื้องต้น-troubleshooting)

---

## 🏗️ ภาพรวมสถาปัตยกรรมระบบ (System Architecture)

ระบบประกอบด้วยอุปกรณ์ **Heltec WiFi LoRa 32 V3 (ESP32-S3 + SX1262)** ทำงานร่วมกัน 3 ระดับ:

```mermaid
graph TD
    subgraph Cloud["Cloud Services"]
        LINE["LINE Messaging / Notify API"]
        MQTT["EMQX Serverless Broker (TLS 8883)"]
        DASH["Web Dashboard (Cloud Run)<br/>Express gateway + Firestore"]
    end

    subgraph Master["Control Center"]
        M100["Master Node 100<br/>(ESP32-S3 + SX1262)<br/>- OLED Status<br/>- 4-Channel Relays<br/>- WiFi Multi"]
    end

    subgraph Relaying["Signal Relay"]
        R101["Repeater Node 101<br/>(Bi-Directional Forwarder)"]
    end

    subgraph Nodes["Data Acquisition Nodes"]
        N1["Node 1: JD (เจดีย์)"]
        N2["Node 2/3: PhraNon & Plastic"]
        N4["Node 4: ThamYai (ถ้ำใหญ่ - Solar/Batt)"]
        N5["Node 5: RongPui (โรงปุ๋ย - Solar/Batt)"]
        N6["Node 6: TaiFa (ใต้ฟ้า)"]
        N7["Node 7: KhonPD (โคนประดู่)"]
        N8["Node 8: SuanMM (สวนมะม่วง)"]
        N20["Node 20: NongPog (SPD กันฟ้าผ่า)"]
    end

    M100 -->|WiFi / HTTPS push| LINE
    M100 <-->|MQTT over TLS| MQTT
    MQTT <-->|MQTT over TLS| DASH
    M100 <-->|LoRa Downlink (Poll) & Uplink (Data)| R101
    R101 <-->|LoRa 923MHz SF12| N1
    R101 <-->|LoRa 923MHz SF12| N2
    R101 <-->|LoRa 923MHz SF12| N4
    R101 <-->|LoRa 923MHz SF12| N5
    R101 <-->|LoRa 923MHz SF12| N6
    R101 <-->|LoRa 923MHz SF12| N7
    R101 <-->|LoRa 923MHz SF12| N8
    R101 <-->|LoRa 923MHz SF12| N20
```

---

## 🔄 หลักการทำงานของระบบ Master Polling (Request-Response Protocol)

ระบบใช้สถาปัตยกรรม **Master-Initiated Polling** เพื่อให้ Master ทราบสถานะออนไลน์/ออฟไลน์ของแต่ละโหนดได้ทันที:

1. **รอบการส่งคำขอ (Polling Cycle):**
   * Master Node (100) จะส่งแพ็กเก็ตคำขอ `MSG_TYPE_POLL_REQ` วนหาโหนดปลายทางทีละโหนดผ่าน Repeater (101) ทุกๆ **3 นาที** (`POLL_CYCLE_INTERVAL_MS`) หรือทันทีเมื่อผู้ใช้สั่งผ่าน MQTT (`request_data`)
2. **การตอบกลับของ Data Nodes (Active Listeners):**
   * Data Nodes ทุกตัวจะเปิดรับสัญญาณ LoRa RX ตลอดเวลา
   * เมื่อได้รับ `POLL_REQ` ที่ตรงกับ Node ID ของตนเอง จะทำการอ่านค่าเซ็นเซอร์ (วัดระยะทางอัลตราโซนิก + คำนวณเปอร์เซ็นต์ หรืออ่านค่าสถานะ SPD และแบตเตอรี่) แล้วส่งกลับหา Master ทันที
3. **ระบบ Auto-Retry & Real-Time Fault Detection:**
   * Master รอคำตอบจากแต่ละโหนดเป็นเวลา **9 วินาที** (`POLL_TIMEOUT_MS_DEFAULT`) และ **15 วินาที** สำหรับ Node 2 (PhraNon) และ Node 3 (Plastic) ที่ใช้บอร์ดเดียวกันอ่านสองถัง (`POLL_TIMEOUT_MS_NODE23`)
   * หากสัญญาณขาดหายหรือถูกรบกวน Master จะ **ส่งคำขอซ้ำทันทีสูงสุด 2 ครั้ง** (รวมส่งทั้งหมด 3 ครั้งต่อรอบ, `MAX_POLL_RETRIES`)
   * หากโหนดไม่ตอบกลับครบทั้ง 3 ครั้งในรอบหนึ่ง ระบบจะนับเป็น **1 รอบที่ล้มเหลว** (`commFailureCount`)
   * เมื่อล้มเหลวติดต่อกันครบ **3 รอบ** (`COMM_FAILURE_THRESHOLD`, ประมาณ 6 นาที นับจากรอบแรกที่ไม่ตอบ เมื่อรอบ Poll ทุก 3 นาที):
     * Master จะเปลี่ยนสถานะของโหนดนั้นเป็น `STATE_COMM_ERROR`
     * ส่งข้อความแจ้งเตือนเข้า LINE ผู้รับ Admin (`LINE_ADMIN_USER_ID_SECRET`) (`"แจ้งเตือน: การสื่อสารขัดข้องที่ DataNode ... (ไม่ตอบกลับคำขอ)"`)
     * ส่งค่า `-1` ขึ้น MQTT ของโหนดนั้น
4. **การตรวจจับ Repeater ขัดข้อง (Repeater Outage Detection):**
   * Master จะระบุว่า **Repeater 101 ขัดข้องหรือไฟดับ** เมื่อเข้าเงื่อนไขอย่างใดอย่างหนึ่งหลังจบรอบ Poll:
     * ไม่มีโหนดใดตอบกลับเลยติดต่อกันครบ Threshold ทุกโหนด
     * หรือมีโหนดตั้งแต่ **3 โหนดขึ้นไป** ขัดข้องพร้อมกัน (`REPEATER_FAIL_NODE_THRESHOLD`) และมีโหนดขัดข้องใหม่ในรอบนั้น
   * เมื่อเข้าเงื่อนไข Master จะส่งแจ้งเตือน Admin และแสดงสถานะ Repeater ขัดข้อง โดยไม่แจ้งเตือนรายโหนดซ้ำ

---

## 📊 รายการโหนดและฟังก์ชันการทำงาน (Nodes Specification)

| Node ID | ชื่องาน / สถานที่ | ประเภทเซ็นเซอร์ | แหล่งจ่ายไฟ | Relay ควบคุม (Master) | รายละเอียด |
| :---: | :--- | :--- | :--- | :---: | :--- |
| **1** | **JD (เจดีย์)** | JSN-SR04T (Ultrasonic) | ไฟหลวง (AC Continuous) | Relay 1 (Pin 7) | วัดระดับน้ำแท็งก์เจดีย์ |
| **2** | **PhraNon (พระนอน)** | JSN-SR04T #1 | ไฟหลวง (AC Continuous) | Relay 2 (Pin 6) | บอร์ดเดียวควบคุม 2 แท็งก์ |
| **3** | **Plastic (พลาสติก)** | JSN-SR04T #2 | ไฟหลวง (AC Continuous) | - | (แชร์บอร์ดกับ Node 2) |
| **4** | **ThamYai (ถ้ำใหญ่)** | JSN-SR04T + ADC Batt | Solar Panel + Battery | Relay 3 (Pin 5) | ตรวจวัดระดับน้ำ + แรงดันแบตเตอรี่ |
| **5** | **RongPui (โรงปุ๋ย)** | JSN-SR04T + ADC Batt | Solar Panel + Battery | Relay 4 (Pin 4) | ตรวจวัดระดับน้ำ + แรงดันแบตเตอรี่ |
| **6** | **TaiFa (ใต้ฟ้า)** | JSN-SR04T | ไฟหลวง (AC Continuous) | - | เฝ้าระวังน้ำหมดแท็งก์นานผิดปกติ |
| **7** | **KhonPD (โคนประดู่)** | JSN-SR04T | ไฟหลวง (AC Continuous) | - | เฝ้าระวังน้ำหมดแท็งก์นานผิดปกติ |
| **8** | **SuanMM (สวนมะม่วง)** | JSN-SR04T | ไฟหลวง (AC Continuous) | - | เฝ้าระวังน้ำหมดแท็งก์นานผิดปกติ |
| **20** | **NongPog (หนองพอก)** | Dry Contact (SPD) | ไฟหลวง (AC Continuous) | - | ตรวจสอบสถานะ Surge Protection + ควบคุมรีเลย์ปั๊มน้ำตามตารางเวลา |
| **101** | **Repeater** | - | ไฟหลวง (AC Continuous) | - | ทวนสัญญาณ 2 ทิศทาง (Downlink/Uplink) |
| **100** | **Master Panel** | 4x Relays + OLED + WiFi | ไฟหลวง (AC Continuous) | - | ศูนย์ควบคุม, แสดงผล, LINE & MQTT Gateway |

### ค่าเกณฑ์ของแต่ละโหนด (Master `nodes[]`)

| Node | Topic | Threshold | Relay | หมายเหตุ |
| :---: | :--- | :---: | :---: | :--- |
| 1 | `JD` | 50% | Relay 1 | |
| 2 | `PhraNon` | 50% | Relay 2 | |
| 3 | `Plastic` | 10% | - | ไม่มี Relay |
| 4 | `ThamYai` | 50% | Relay 3 | มีการแจ้งเตือนแบตเตอรี่ |
| 5 | `RongPui` | 50% | Relay 4 | มีการแจ้งเตือนแบตเตอรี่ |
| 6 / 7 / 8 | `TaiFa` / `KhonPD` / `SuanMM` | < 10% นาน 2 ชม. | - | ใช้กฎน้ำหมดแท็งก์นานผิดปกติ |
| 20 | `NongPog` | - | - | SPD (1 = เสีย) |

---

## 🔌 ฮาร์ดแวร์และการต่อวงจร (Hardware & Pinouts)

### 1. Single Ultrasonic Nodes (Node 1, 4, 6, 7, 8)
* **Trigger Pin:** GPIO `6`
* **Echo Pin:** GPIO `7`
* **Vext Control (Sensor Power):** GPIO `36` บน Heltec V3 (Active LOW: `LOW` = เปิดไฟเซ็นเซอร์)
* **Manual OLED Inspection Button:** GPIO `0` (PRG Button)
* **Battery ADC Reading (เฉพาะ Node 4):**
  * ADC Input: GPIO `1`
  * ADC Control: GPIO `37` (เปิดวงจร Voltage Divider ก่อนอ่าน)

### 2. Node 5 (RongPui)
* **Trigger Pin:** GPIO `47`
* **Echo Pin:** GPIO `48`
* **Battery ADC Reading:** ADC Input GPIO `1`, ADC Control GPIO `37` (ตั้ง `HELTEC_BATTERY_IS_V3_2 = 1`)
* **Blind Zone:** อ่านระยะใกล้กว่า 25 cm ไม่ได้

### 3. Dual Ultrasonic Node (Node 2 & 3: PhraNon & Plastic)
* **Tank 2 (PhraNon):** Trigger = GPIO `46`, Echo = GPIO `45`
* **Tank 3 (Plastic):** Trigger = GPIO `47`, Echo = GPIO `48`
* **Vext Control:** GPIO `36`

### 4. SPD Node (Node 20: NongPog)
* **SPD Status Pin:** GPIO `4` (Input Pull-up, รองรับคอนฟิกแบบ Fail-Safe NC/NO ด้วย `SPD_IS_NC`)
* **Pump Relay (ปั๊มน้ำหนองพอก):** GPIO `5` (Active LOW, ค่าตั้งใน `PUMP_RELAY_PIN` / `PUMP_RELAY_ON_LEVEL`)
  * ปั๊มหนองพอกมี 2 ระบบ: ใช้ไฟ DC จาก Solar Cell หรือไฟ AC 220V โดยสลับด้วยสวิตช์แสงแดด
  * รีเลย์ต่อ**ขนาน**กับสวิตช์แสงแดดเดิม เพื่อให้ระบบเดิมทำงานต่อได้หาก Node 20 มีปัญหา

#### ตารางเวลาควบคุมรีเลย์ปั๊มน้ำ (Pump Schedule)
| ช่วงเวลา (ทุกวัน) | รีเลย์ปั๊ม | ผู้ควบคุมปั๊ม |
| :--- | :---: | :--- |
| 05:00 - 09:30 | ON | รีเลย์จาก Node 20 (แดดอ่อน ปั๊มทำงานไม่เต็มที่ จึงบังคับเปิด) |
| 09:30 - 15:00 | OFF | สวิตช์แสงแดดเดิม |
| 15:00 - 18:00 | ON | รีเลย์จาก Node 20 (แดดอ่อนช่วงบ่าย) |
| 18:00 - 05:00 | OFF | สวิตช์แสงแดดเดิม |

* **แหล่งเวลา:** Master (Node 100) ส่งเวลาปัจจุบัน (วินาทีนับจากเที่ยงคืน ตามเวลาไทย) มากับ `POLL_REQ` ในฟิลด์ `auxValue` ทุกครั้งที่ Poll Node 20 (ทุก 3 นาที) เมื่อ Master sync NTP แล้วเท่านั้น
* Node 20 เก็บเวลาไว้และนับต่อเองด้วย `millis()` ระหว่างรอบ Poll ตรวจสอบเวลาทุก ~1 วินาที
* **Fail-safe:** ก่อนได้รับเวลาจาก Master (เช่น หลังบูตหรือ Master ยังไม่ sync NTP) รีเลย์จะ **OFF** ปั๊มจะทำงานตามสวิตช์แสงแดดเดิมเท่านั้น

### 5. Master Node (Node 100)
* **Relay Outputs (Active Low):**
  * Relay 1 (JD): GPIO `7`
  * Relay 2 (PhraNon): GPIO `6`
  * Relay 3 (ThamYai): GPIO `5`
  * Relay 4 (RongPui): GPIO `4`
* **Display Wake Button:** GPIO `1` (พร้อมวงจร Hardware RC Filter 2kΩ / 4.7µF, กดครั้งเดียวเพื่อเปิดจอสว่างนาน 2 นาที; ไม่ใช่ปุ่มรีเซ็ต)
* **Status LED (Feedback):** GPIO `35` (White LED บนบอร์ด)
* **OLED Display:** Built-in SSD1306 (SDA = GPIO `17`, SCL = GPIO `18`, RST = GPIO `21`)

---

## 🗂️ โครงสร้างโปรเจกต์ (Project Structure)

```text
├── platformio.ini          # PlatformIO environments (1 env = 1 firmware)
├── src/                    # ซอร์สโค้ดของแต่ละโหนด (Node_*.cpp, Board_Health_Check_*.cpp, Node_Test_*.cpp)
├── include/
│   ├── NodeConfig.h        # ค่าคงที่ Polling/Retry, โครงสร้างแพ็กเก็ต LoRa, โครงสร้าง Node
│   ├── secrets.example.h   # แม่แบบ Secret (คัดลอกเป็น secrets.h, ไม่ถูก commit)
│   └── README.md           # ไฟล์ประกอบ (ซ้ำกับ README นี้บางส่วน)
├── lib/                    # ไลบรารีที่ vendor มา: Heltec_ESP32_Dev-Boards, PubSubClient, SX12XXLT_LoRa_library, SimpleTimer-master
├── dashboard/              # Web Dashboard gateway (Node.js + Express + MQTT + Firestore) และสคริปต์ deploy ไป Cloud Run
├── src/flows.json          # Node-RED flows (ดูคำอธิบายใน src/README.md)
└── docs/, test/            # รูปภาพประกอบ / โฟลเดอร์ทดสอบ (ยังไม่มีเทสต์อัตโนมัติ)
```

---

## ⚙️ การตั้งค่าและการคอมไพล์ (Configuration & Build)

โปรเจกต์นี้จัดการซอร์สโค้ดและไลบรารีผ่าน **PlatformIO** (framework `arduino`, board `heltec_wifi_lora_32_V3`, `monitor_speed = 115200`)

### Environments ใน `platformio.ini`

| Environment | ไฟล์ซอร์ส | ใช้สำหรับ |
| :--- | :--- | :--- |
| `node_1_jd` | `Node_01_JD.cpp` | Data Node 1 (JD) |
| `node_2_3_phranon_plastic` | `Node_02_03_PhraNon_Plastic.cpp` | Data Node 2 & 3 (บอร์ดเดียว 2 แท็งก์) |
| `node_4_thamyai` | `Node_04_ThamYai.cpp` | Data Node 4 (ถ้ำใหญ่, Solar + แบตเตอรี่) |
| `node_5_rongpui` | `Node_05_RongPui.cpp` | Data Node 5 (โรงปุ๋ย, Solar + แบตเตอรี่) |
| `node_6_taifa` | `Node_06_TaiFa.cpp` | Data Node 6 (ใต้ฟ้า) |
| `node_7_khonpd` | `Node_07_KhonPD.cpp` | Data Node 7 (โคนประดู่) |
| `node_8_suanmm` | `Node_08_SuanMM.cpp` | Data Node 8 (สวนมะม่วง) |
| `node_20_nongpog` | `Node_20_SPD_NongPog.cpp` | SPD Node 20 (หนองพอก) |
| `repeater_node_101` | `Node_101_Repeater.cpp` | Repeater 101 |
| `master_node_100` | `Node_100_Master_MainPannel.cpp` | Master Panel 100 |
| `node_test_jd_nosensor` | `Node_Test_JD_NoSensor.cpp` | ทดสอบ Node 1 โดยไม่มีเซ็นเซอร์ (extends `node_1_jd`) |
| `node_test_thamyai_sender` | `Node_Test_ThamYai_LoRa_Sender.cpp` | ทดสอบส่ง LoRa จาก Node 4 |
| `node_test_repeater_receiver` | `Node_Test_Repeater_Receiver.cpp` | ทดสอบรับ LoRa ที่ Repeater |
| `master_test_relay_led` | `Node_Test_Master_RelayLED.cpp` | ทดสอบ Relay และ LED บน Master |
| `node_test_nongpog_pump_relay` | `Node_Test_NongPog_Pump_Relay.cpp` | ทดสอบรีเลย์ปั๊มหนองพอก (GPIO 5) สลับ ON/OFF ทุก 3 วินาที แสดงสถานะบนจอ (extends `node_20_nongpog`) |
| `node_test_vext_out_pin` | `Node_Test_Vext_Out_Pin.cpp` | ทดสอบขา Vext |
| `node_test_battery_button` | `Node_Test_Battery_Button.cpp` | ทดสอบแบตเตอรี่และปุ่ม |
| `Hardware_Test_Pin47` | `Hardware_Test_Pin47.cpp` | ทดสอบขา GPIO 47 |
| `board_health_check_new` | `Board_Health_Check_NewBoard.cpp` | ตรวจสุขภาพบอร์ดใหม่ |
| `board_health_check_suspect` | `Board_Health_Check_SuspectBoard.cpp` | ตรวจสุขภาพบอร์ดที่สงสัยว่าเสีย |

### การตั้งค่าความลับ (คัดลอก `include/secrets.example.h` เป็น `include/secrets.h` ซึ่งอยู่ใน `.gitignore`)
* **WiFi:** `WIFI_SSID`, `WIFI_PASSWORD`
* **MQTT:** `MQTT_SERVER`, `MQTT_USERNAME`, `MQTT_PASSWORD` (Port 8883 และ Root CA อยู่ใน `src/Node_100_Master_MainPannel.cpp`)
* **LINE Messaging API:** `LINE_CHANNEL_ACCESS_TOKEN`, `LINE_USER_ID_SECRET` (ผู้รับแจ้งเตือนระดับน้ำ/SPD), `LINE_ADMIN_USER_ID_SECRET` (ผู้รับแจ้งเตือนระบบ เช่น Comm Error, Repeater, แบตเตอรี่)
* **Web Dashboard (ไม่บังคับ):** `HISTORY_URL`, `HISTORY_TOKEN` — หากว่างจะปิดการส่งประวัติขึ้นเว็บแอป

### คำสั่งคอมไพล์ผ่าน PlatformIO CLI:
```bash
# คอมไพล์ทุก Environment
pio run

# คอมไพล์ environment เดียว
pio run -e node_1_jd

# คอมไพล์และอัปโหลดเฉพาะ Master Node
pio run -e master_node_100 -t upload

# คอมไพล์และอัปโหลดเฉพาะ Repeater
pio run -e repeater_node_101 -t upload
```

---

## 📡 MQTT Topics & API Specification

### ⚙️ การเชื่อมต่อ Broker
* **Server:** EMQX Serverless `a7821161.ala.us-east-1.emqxsl.com` (Secure TLS Port 8883)
* **Protocol:** MQTTS with DigiCert Global Root G2 Certificate

### 📤 Telemetry Publish Topics (Master ➔ Dashboard / Node-RED)

| Topic | Description | Payload Format |
| :--- | :--- | :--- |
| `JD` | ระดับน้ำแท็งก์เจดีย์ | `0` - `100` (%) (หรือ `-1` เมื่อ Error) |
| `PhraNon` | ระดับน้ำแท็งก์พระนอน | `0` - `100` (%) |
| `Plastic` | ระดับน้ำแท็งก์พลาสติก | `0` - `100` (%) |
| `ThamYai` | ระดับน้ำแท็งก์ถ้ำใหญ่ | `0` - `100` (%) |
| `RongPui` | ระดับน้ำแท็งก์โรงปุ๋ย | `0` - `100` (%) |
| `TaiFa` | ระดับน้ำแท็งก์ใต้ฟ้า | `0` - `100` (%) |
| `KhonPD` | ระดับน้ำแท็งก์โคนประดู่ | `0` - `100` (%) |
| `SuanMM` | ระดับน้ำแท็งก์สวนมะม่วง | `0` - `100` (%) |
| `NongPog` | สถานะกันฟ้าผ่า (SPD) | `0` = ปกติ, `1` = เสีย/ชำรุด |
| `ThamYai/battery` | แรงดันแบตเตอรี่ถ้ำใหญ่ | `0.00` - `4.20` (V) |
| `RongPui/battery` | แรงดันแบตเตอรี่โรงปุ๋ย | `0.00` - `4.20` (V) |
| `notification_status` | สถานะระบบแจ้งเตือน | `1` = เปิดใช้งาน, `0` = ปิด |
| `message` | บันทึกข้อความและ Log สถานะ | String ข้อความอธิบายสถานะ |
| `link_quality/<Topic>` | คุณภาพลิงก์ (RSSI/SNR) จาก Node ถึง Repeater | ข้อความ RSSI/SNR |
| `master_status` | สถานะออนไลน์ของ Master (Last Will) | `online` / `offline` (retained) |
| `master_last_update` | เวลาจริง (NTP) ของชุดข้อมูลล่าสุด | String เวลา (retained) |

> Telemetry ทั้งหมดส่งแบบ **retained** เพื่อให้ผู้ Subscribe ได้ค่าล่าสุดทันทีเมื่อเชื่อมต่อ และส่งเป็นชุดหลังจบแต่ละรอบ Poll

### 📥 Remote Control Subscribe Topics (Dashboard / App ➔ Master)

| Topic | Description | Payload |
| :--- | :--- | :--- |
| `request_data` | สั่งให้ Master ส่ง Poll หาเซ็นเซอร์ทุกตัวและอัปเดตข้อมูลทันที | ส่ง `1` |
| `notification_control` | เปิด/ปิด ระบบแจ้งเตือนและการทำงานของ Relay | `1` = เปิด, `0` = ปิด |
| `reset_notification` | รีเซ็ตสถานะแจ้งเตือนและปลด Relay ทุกตัว | ส่ง `1` |
| `reset_system` | สั่ง Reboot บอร์ด Master จากระยะไกล | ส่ง `1` |

---

## 🌐 แดชบอร์ดเว็บ (Web Dashboard)

โฟลเดอร์ `dashboard/` เป็น Gateway (Node.js + Express) ที่ Subscribe ข้อมูลจาก MQTT Broker, เก็บประวัติไว้ใน Firestore และให้บริการหน้าเว็บแดชบอร์ด รันบน Google Cloud Run (`asia-southeast1`)

* **Endpoints หลัก:** `GET /api/dashboard`, `GET /api/logs`, `GET /api/levels`, `POST /api/history` (รับประวัติจาก Master ด้วย `HISTORY_TOKEN`), `POST /api/notification`, `POST /api/command` (ต้องใส่ `CONTROL_PASSWORD`)
* **คำสั่งที่ส่งไปยัง Master ผ่าน `/api/command`:** `request_data`, `reset_notification`, `reset_system`
* **ตัวแปรสภาพแวดล้อม (`dashboard/.env`):** `MQTT_URL`, `MQTT_USERNAME`, `MQTT_PASSWORD`, `HISTORY_TOKEN`, `CONTROL_PASSWORD`, `PORT` (ค่าเริ่มต้น 4173)
* **การ Deploy:** ใช้ `dashboard/deploy.sh` เท่านั้น **ห้ามรัน `gcloud run deploy` โดยตรง** เพราะจะลบ Env Var เดิมทั้งหมดของ Service
* รายละเอียดเพิ่มเติม: [dashboard/README.md](dashboard/README.md)

---

## 🔔 การแจ้งเตือนและการกู้คืนสถานะ (Alerts & Recovery Logic)

1. **ระดับน้ำต่ำกว่าเกณฑ์ (Low Water Threshold):**
   * ต้องอ่านค่าได้ต่ำกว่า Threshold **ติดต่อกัน 10 รอบ Poll** (`LOW_THRESHOLD`) จึงจะแจ้งเตือน (ประมาณ 30 นาที)
   * สั่งเปิด Relay ประจำแท็งก์ และส่งข้อความเตือนเข้า LINE (ผู้รับทั่วไป `LINE_USER_ID_SECRET`)
   * เมื่อระดับน้ำกลับมาปกติ Relay จะถูกปิดอัตโนมัติ และสถานะกลับเป็นปกติ
2. **น้ำหมดแท็งก์ผิดปกติ (TaiFa, KhonPD, SuanMM):**
   * หากระดับน้ำต่ำกว่า 10% ต่อเนื่องเกิน 2 ชั่วโมง จะส่งแจ้งเตือนพิเศษ (ไม่มี Relay)
3. **แบตเตอรี่ต่ำ (Low Battery Alert):**
   * สำหรับ Node 4 และ Node 5 หากแบตเตอรี่ต่ำกว่า `2.40V` ระบบจะส่งแจ้งเตือนไปยัง Admin ครั้งเดียว
   * จะไม่แจ้งซ้ำจนกว่าแบตเตอรี่จะกลับมาสูงกว่า `3.50V` (ป้องกันการแจ้งเตือนรัวเมื่อค่าแกว่ง) จึงส่งข้อความ "กลับมาปกติ"
4. **SPD (Node 20):** เมื่อสถานะเป็น "เสีย/ชำรุด" จะส่งแจ้งเตือนเข้า LINE กลุ่มผู้ใช้ทั่วไป
5. **การสื่อสารขัดข้อง (Comm Error):** ดูรายละเอียดในหัวข้อ Polling ด้านบน แจ้งเตือนไปยัง Admin
6. **การกู้คืนระบบ (Auto-Recovery & Grace Period):**
   * เมื่อโหนดที่เคยขาดการติดต่อตอบกลับสำเร็จ Master จะเปลี่ยนสถานะกลับเป็น `STATE_NORMAL` ทันที และอัปเดตสถานะบน MQTT ทันที
   * หาก Repeater เพิ่งกลับมาทำงานภายใน **15 นาที** (`RECOVERY_GRACE_PERIOD`) ระบบจะกู้คืนโหนดแบบเงียบ ไม่ส่ง LINE รายโหนดซ้ำ
   * การกลับมาของ Repeater ทั้งระบบจะแจ้งเตือน Admin หนึ่งครั้ง

---

## 🛠️ การแก้ปัญหาเบื้องต้น (Troubleshooting)

* **ระดับน้ำแสดง -1 หรือค่าคงที่ผิดปกติ:**
  * ตรวจสอบสิ่งกีดขวางหน้าเซ็นเซอร์ Ultrasonic JSN-SR04T (ค่าระยะที่อ่านไม่ได้ในโค้ด: Node 5 กำหนด Blind Zone ไว้ที่ 25 cm)
  * ตรวจสอบสาย Trigger/Echo และไฟเลี้ยง Vext
* **ขึ้นแจ้งเตือนการสื่อสารขัดข้องพร้อมกันหลายโหนด:**
  * แสดงว่า **Repeater 101** ไฟดับหรือมีปัญหา ให้ตรวจสอบจุดติดตั้ง Repeater และ Log Serial ของ Repeater
* **LINE ไม่แจ้งเตือน:**
  * ตรวจสอบการเชื่อมต่ออินเทอร์เน็ตของ Master Node บนหน้าจอ OLED
  * ตรวจสอบอายุและสิทธิ์ของ `LINE_CHANNEL_ACCESS_TOKEN` และ User ID ใน `secrets.h`
* **ปุ่มบน Master กดแล้วจอไม่ติด:**
  * ดูไฟ LED สีขาว (GPIO 35) ขณะกดปุ่มค้าง: **LED ติดแต่จอไม่ติด** = ปัญหาอยู่ที่จอ/สายจอ (Serial จะขึ้น `ERROR: OLED not responding on I2C` ถ้าจอไม่ตอบ) ส่วน **LED ไม่ติด** = บอร์ดไม่เห็นการกดปุ่ม ให้ตรวจสายปุ่ม
  * ถ้า LED ติดค้างตลอดและ Serial ขึ้น `WARNING: Display button line stuck LOW` แสดงว่าขา GPIO 1 ไม่กลับเป็น HIGH (ขานี้มี R 100kΩ ลง GND จากวงจรวัดแบตของบอร์ด) ให้เพิ่ม R pull-up ภายนอก 10kΩ ระหว่าง GPIO 1 กับ 3V3
  * ตรวจสายไฟของจอ OLED ว่าไม่ขาดหรือแตะกัน และวัดแรงดันไฟเลี้ยงจอให้ได้ประมาณ 5V
  * ปุ่มเปิดจอ (GPIO 1) ไม่ได้รีเซ็ตระบบ การรีเซ็ตต้องสั่งผ่าน MQTT (`reset_system`) หรือรอรีบูตอัตโนมัติทุก 12 ชั่วโมง

---

## 📚 เอกสารอ้างอิงด้านแบตเตอรี่และ ADC (Battery / ADC Reference)

- [Digital Concepts – Battery Management (Heltec WiFi LoRa 32 V3 / V3.2)](https://digitalconcepts.net.au/arduino/index.php?op=Battery)
  * เป็นข้อมูลอ้างอิงหลักสำหรับการวัดแรงดันแบตเตอรี่บนบอร์ด Heltec WiFi LoRa 32 V3 / V3.2
  * ครอบคลุมเรื่อง voltage divider, ADC attenuation, GPIO ที่ใช้ร่วมกับแบตเตอรี่, และความแตกต่างของ logic `ADC_Ctrl` ระหว่าง V3 กับ V3.2
  * สำหรับโครงการนี้มีประโยชน์มาก เพราะ Node 4 และ Node 5 ใช้แบตเตอรี่โซลาร์ + ADC เพื่อคำนวณแรงดันแบตเตอรี่แบบ real-time

- [Heltec Hardware Update Logs](https://docs.heltec.org/en/node/esp32/dev-board/hardware_update_log.html)
  * ใช้เป็นข้อมูลประกอบเมื่อต้องยืนยันว่าบอร์ดแต่ละรุ่นมีการเปลี่ยน GPIO และ logic การอ่านแบตเตอรี่ที่ไม่เหมือนกัน

> สรุปสั้น: ไฟล์อ้างอิงนี้ช่วยอธิบายว่าการวัดแบตเตอรี่บน ESP32 ต้องคำนึงถึง voltage divider, ADC attenuation และ polarity ของ `ADC_Ctrl` ที่แตกต่างกันตามรุ่นบอร์ด Heltec โดยเฉพาะ V3 กับ V3.2

---

**Wat Doi Water & SPD Monitoring System**  
*Built for robustness, remote mountain terrain reliability, and real-time fault tolerance.*
