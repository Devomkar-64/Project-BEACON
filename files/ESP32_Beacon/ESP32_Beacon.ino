/*
  ============================================================
  PROJECT BEACON — ESP32 Firmware
  Custom Server Edition (Blynk library removed)
  By Omkar Maind & Daksh Kalbande, Class 9B
  ============================================================

  FLASH THIS ON BOTH ESP32 BOARDS.
  Change FLOOR to 1 or 2 depending on which board.

  Libraries needed (install in Arduino IDE):
    - ArduinoJson  by Benoit Blanchon
    - DHT sensor library  by Adafruit

  Pin map (matches your original project):
    DHT11    → GPIO 4
    MQ2      → GPIO 34  (analog, ADC1)
    IR Flame → GPIO 35  (digital, LOW = fire)
    IR Motion→ GPIO 27  (digital, HIGH = motion)
    Buzzer   → GPIO 25
    Red LED  → GPIO 26
    Lights   → V10=GPIO 2, V11=GPIO 5, V12=GPIO 18,
               V13=GPIO 19, V14=GPIO 21, V15=GPIO 22
  ============================================================
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

// ============================================================
// ⚙️  CONFIGURE THESE BEFORE FLASHING
// ============================================================

#define FLOOR         2          // 1 or 2 — FLOOR 2 THIS BOARD
#define WIFI_SSID     "STEAMLAB"        // ← CHANGE THIS
#define WIFI_PASS     "11111111"    // ← CHANGE THIS

// IP of the computer running server.js
// Run: ipconfig (Windows) → find "IPv4 Address" under your WiFi adapter
// EXAMPLE: 192.168.1.100 — CHANGE THIS TO YOUR COMPUTER'S IP
#define SERVER_IP     "192.168.137.71"         // ← CHANGE THIS
#define SERVER_PORT   3000

// ============================================================
// PIN DEFINITIONS
// ============================================================

#define DHT_PIN       4
#define DHT_TYPE      DHT11
#define MQ2_PIN       35
#define FLAME_PIN     19
#define MOTION_PIN    18
#define BUZZER_PIN    33
#define RED_LED_PIN   32

// Classroom light pins — V10 to V15
// Matches CLASSROOMS map in Voice_model.py
const int LIGHT_PINS[6] = {13, 12, 14, 27, 26, 25};
// index 0 = V10 (room 1 or 7), 1 = V11 (room 2 or 8), etc.

DHT dht(DHT_PIN, DHT_TYPE);

// ============================================================
// STATE
// ============================================================

bool lightState[6]     = {false};
bool fireActive        = false;
bool buzzerActive      = false;
bool emergencyActive   = false;
bool emergencyFlashOn  = false;
unsigned long emergencyStart    = 0;
unsigned long lastFlashToggle   = 0;
unsigned long bootTime          = 0;
unsigned long fireConfirmStart  = 0;
int fireConfirmCount          = 0;
unsigned long fireWarmupEnd     = 0;
bool lastMotion         = false;
float lastTemp         = NAN;
float lastHumidity     = NAN;
unsigned long lastDataSend    = 0;
unsigned long lastCommandPoll = 0;
unsigned long lastBuzzerTime  = 0;

char serverBase[64];

// ============================================================
// SETUP
// ============================================================

void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.println("\n=============================");
  Serial.println("  PROJECT BEACON — ESP32");
  Serial.printf("  Floor %d\n", FLOOR);
  Serial.println("=============================\n");

  // Pin modes
  dht.begin();
  pinMode(FLAME_PIN,   INPUT);
  pinMode(MOTION_PIN,  INPUT);
  pinMode(BUZZER_PIN,  OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);

  for (int i = 0; i < 6; i++) {
    pinMode(LIGHT_PINS[i], OUTPUT);
    digitalWrite(LIGHT_PINS[i], LOW);
  }

  // Build server base URL
  snprintf(serverBase, sizeof(serverBase), "http://%s:%d", SERVER_IP, SERVER_PORT);

  // WiFi
  bootTime = millis();
  Serial.printf("Connecting to %s ", WIFI_SSID);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected!");
  Serial.printf("IP: %s\n\n", WiFi.localIP().toString().c_str());
}

// ============================================================
// LOOP
// ============================================================

void loop() {
  unsigned long now = millis();

  // Send sensor data every 2 seconds
  if (now - lastDataSend >= 2000) {
    lastDataSend = now;
    sendSensorData();
  }

  // Poll for light commands every 1 second
  if (now - lastCommandPoll >= 1000) {
    lastCommandPoll = now;
    pollCommands();
  }

  if (emergencyActive) {
    if (now - lastFlashToggle >= 200) {
      emergencyFlashOn = !emergencyFlashOn;
      for (int i = 0; i < 6; i++) {
        digitalWrite(LIGHT_PINS[i], emergencyFlashOn ? HIGH : LOW);
      }
      digitalWrite(BUZZER_PIN, emergencyFlashOn ? HIGH : LOW);
      digitalWrite(RED_LED_PIN, emergencyFlashOn ? HIGH : LOW);
      lastFlashToggle = now;
    }

    if (now - emergencyStart >= 8000) {
      emergencyActive = false;
      buzzerActive = false;
      for (int i = 0; i < 6; i++) {
        digitalWrite(LIGHT_PINS[i], lightState[i] ? HIGH : LOW);
      }
      digitalWrite(BUZZER_PIN, LOW);
      digitalWrite(RED_LED_PIN, LOW);
      Serial.println("[EMERGENCY] Emergency pattern ended.");
    }
  } else if (buzzerActive && now - lastBuzzerTime >= 10000) {
    digitalWrite(BUZZER_PIN, LOW);
    digitalWrite(RED_LED_PIN, LOW);
    buzzerActive = false;
  }
}

// ============================================================
// SEND SENSOR DATA
// POST /esp32/data
// ============================================================

void sendSensorData() {
  // Read sensors
  float temp     = dht.readTemperature();
  float humidity = dht.readHumidity();
  int   smoke    = analogRead(MQ2_PIN);
  bool  flame    = (digitalRead(FLAME_PIN) == LOW);   // LOW = fire
  bool  motion   = (digitalRead(MOTION_PIN) == LOW);  // LOW = motion detected

  // Validate DHT reading and retry once if needed
  bool dhtOk = !isnan(temp) && !isnan(humidity);
  if (!dhtOk) {
    Serial.println("[Sensor] DHT read failed, retrying.");
    delay(250);
    temp     = dht.readTemperature();
    humidity = dht.readHumidity();
    dhtOk = !isnan(temp) && !isnan(humidity);
  }

  if (dhtOk) {
    lastTemp     = temp;
    lastHumidity = humidity;
  } else {
    Serial.println("[Sensor] DHT still failed, using last known values if available.");
    if (!isnan(lastTemp)) temp = lastTemp;
    if (!isnan(lastHumidity)) humidity = lastHumidity;
  }

  // Motion sensor toggles classroom 8 in the server
  if (motion != lastMotion) {
    lastMotion = motion;
    char cmdUrl[128];
    int value = motion ? 1 : 0;
    snprintf(cmdUrl, sizeof(cmdUrl), "%s/dashboard/control", serverBase);
    StaticJsonDocument<128> cmdDoc;
    cmdDoc["floor"] = 2;
    cmdDoc["room"]  = 8;
    cmdDoc["value"] = value;
    cmdDoc["source"] = "esp32";
    String cmdPayload;
    serializeJson(cmdDoc, cmdPayload);

    HTTPClient cmdHttp;
    cmdHttp.begin(cmdUrl);
    cmdHttp.addHeader("Content-Type", "application/json");
    int cmdCode = cmdHttp.POST(cmdPayload);
    if (cmdCode > 0) {
      Serial.printf("[Motion] Room 8 %s → %d\n", motion ? "ON" : "OFF", value);
    } else {
      Serial.printf("[Motion] Failed control POST: %d\n", cmdCode);
    }
    cmdHttp.end();
  }

  // Determine fire status string
  // This is the EXACT same string Voice_model.py checks:
  // "fire detected" and "fire ended"
  String fireStatus = "normal";
  bool fireCondition = (flame || smoke > 2400);

  if (fireWarmupEnd == 0) {
    fireWarmupEnd = bootTime + 15000;
  }

  if (millis() > fireWarmupEnd) {
    if (fireCondition) {
      if (fireConfirmCount == 0) {
        fireConfirmStart = millis();
      }
      fireConfirmCount++;
    } else {
      fireConfirmCount = 0;
    }
  }

  if (fireConfirmCount >= 4 && !fireActive && millis() - fireConfirmStart >= 3000) {
    fireActive = true;
    fireStatus = "fire detected";
    emergencyActive = true;
    emergencyStart = millis();
    lastFlashToggle = millis();
    emergencyFlashOn = false;
    Serial.println("[ALERT] Fire confirmed. Starting emergency pattern.");
  } else if (fireActive && !fireCondition) {
    fireActive = false;
    fireStatus = "fire ended";
    Serial.println("[OK] Fire resolved.");
  } else if (fireActive) {
    fireStatus = "fire detected";
  }

  // Build JSON payload
  StaticJsonDocument<256> doc;
  doc["floor"]       = FLOOR;
  if (!isnan(temp))        doc["temp"]        = temp;
  if (!isnan(humidity))    doc["humidity"]    = humidity;
  doc["smoke"]       = smoke;
  doc["flame"]       = flame ? 1 : 0;
  doc["motion"]      = motion ? 1 : 0;
  doc["fire_status"] = fireStatus;

  String payload;
  serializeJson(doc, payload);

  // POST to server
  char url[128];
  snprintf(url, sizeof(url), "%s/esp32/data", serverBase);

  HTTPClient http;
  Serial.printf("[Debug] POST URL: %s\n", url);
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(payload);

  if (code > 0) {
    Serial.printf("[Data] Sent → T:%.1f H:%.0f S:%d F:%d Fire:%s\n",
      temp, humidity, smoke, flame, fireStatus.c_str());
  } else {
    Serial.printf("[Data] POST failed: %d\n", code);
  }
  http.end();
}

// ============================================================
// POLL FOR COMMANDS (light on/off from dashboard/Phoenix)
// GET /esp32/commands/:floor
// Returns JSON array: [{ "pin": "V10", "value": "1" }, ...]
// ============================================================

void pollCommands() {
  char url[128];
  snprintf(url, sizeof(url), "%s/esp32/commands/%d", serverBase, FLOOR);

  HTTPClient http;
  http.begin(url);
  int code = http.GET();

  if (code == 200) {
    String body = http.getString();

    StaticJsonDocument<512> doc;
    if (deserializeJson(doc, body) == DeserializationError::Ok) {
      JsonArray cmds = doc.as<JsonArray>();

      for (JsonObject cmd : cmds) {
        const char* pin   = cmd["pin"];
        const char* value = cmd["value"];
        int         val   = atoi(value);

        int idx = pinToIndex(pin);
        if (idx >= 0 && idx < 6) {
          lightState[idx] = (val == 1);
          if (!emergencyActive) {
            digitalWrite(LIGHT_PINS[idx], lightState[idx] ? HIGH : LOW);
          }
          Serial.printf("[Light] %s → %s\n", pin, lightState[idx] ? "ON" : "OFF");
        } else if (strcmp(pin, "BUZZER") == 0) {
          buzzerActive = (val == 1);
          if (!emergencyActive) {
            digitalWrite(BUZZER_PIN, buzzerActive ? HIGH : LOW);
          }
          if (buzzerActive) lastBuzzerTime = millis();
          Serial.printf("[Buzzer] %s\n", buzzerActive ? "ON" : "OFF");
        } else if (strcmp(pin, "RED_LED") == 0) {
          if (!emergencyActive) {
            digitalWrite(RED_LED_PIN, val ? HIGH : LOW);
          }
          Serial.printf("[Red LED] %s\n", val ? "ON" : "OFF");
        }
      }
    }
  }
  http.end();
}

// ============================================================
// HELPER — Convert pin name to array index
// V10→0, V11→1, V12→2, V13→3, V14→4, V15→5
// ============================================================

int pinToIndex(const char* pin) {
  if (strcmp(pin, "V10") == 0) return 0;
  if (strcmp(pin, "V11") == 0) return 1;
  if (strcmp(pin, "V12") == 0) return 2;
  if (strcmp(pin, "V13") == 0) return 3;
  if (strcmp(pin, "V14") == 0) return 4;
  if (strcmp(pin, "V15") == 0) return 5;
  return -1;
}
