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

#define FLOOR         1          // 1 or 2
#define WIFI_SSID     "YOUR_WIFI_NAME"
#define WIFI_PASS     "YOUR_WIFI_PASSWORD"

// IP of the computer running server.js
// Run ipconfig (Windows) or ifconfig (Mac/Linux) to find it
#define SERVER_IP     "192.168.1.100"
#define SERVER_PORT   3000

// ============================================================
// PIN DEFINITIONS
// ============================================================

#define DHT_PIN       4
#define DHT_TYPE      DHT11
#define MQ2_PIN       34
#define FLAME_PIN     35
#define MOTION_PIN    27
#define BUZZER_PIN    25
#define RED_LED_PIN   26

// Classroom light pins — V10 to V15
// Matches CLASSROOMS map in Voice_model.py
const int LIGHT_PINS[6] = {2, 5, 18, 19, 21, 22};
// index 0 = V10 (room 1 or 7), 1 = V11 (room 2 or 8), etc.

DHT dht(DHT_PIN, DHT_TYPE);

// ============================================================
// STATE
// ============================================================

bool lightState[6]     = {false};
bool fireActive        = false;
bool buzzerActive      = false;
unsigned long lastDataSend    = 0;
unsigned long lastCommandPoll = 0;
unsigned long lastBuzzerTime  = 0;

const char* SERVER = "http://" SERVER_IP ":" + String(SERVER_PORT);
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

  // Buzzer auto-stop after 10 seconds
  if (buzzerActive && now - lastBuzzerTime >= 10000) {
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
  bool  motion   = (digitalRead(MOTION_PIN) == HIGH);

  // Validate DHT reading
  if (isnan(temp) || isnan(humidity)) {
    Serial.println("[Sensor] DHT read failed, skipping.");
    return;
  }

  // Determine fire status string
  // This is the EXACT same string Voice_model.py checks:
  // "fire detected" and "fire ended"
  String fireStatus = "normal";
  if (flame || smoke > 800) {
    if (!fireActive) {
      fireActive = true;
      fireStatus = "fire detected";
      // Trigger buzzer + red LED
      digitalWrite(BUZZER_PIN, HIGH);
      digitalWrite(RED_LED_PIN, HIGH);
      buzzerActive   = true;
      lastBuzzerTime = millis();
      Serial.println("[ALERT] FIRE DETECTED!");
    } else {
      fireStatus = "fire detected";   // already active, keep reporting
    }
  } else {
    if (fireActive) {
      fireActive = false;
      fireStatus = "fire ended";
      digitalWrite(BUZZER_PIN, LOW);
      digitalWrite(RED_LED_PIN, LOW);
      Serial.println("[OK] Fire resolved.");
    } else {
      fireStatus = "normal";
    }
  }

  // Build JSON payload
  StaticJsonDocument<256> doc;
  doc["floor"]       = FLOOR;
  doc["temp"]        = temp;
  doc["humidity"]    = humidity;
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

        // Map V10–V15 to light pin index
        int idx = pinToIndex(pin);
        if (idx >= 0 && idx < 6) {
          lightState[idx] = (val == 1);
          digitalWrite(LIGHT_PINS[idx], lightState[idx] ? HIGH : LOW);
          Serial.printf("[Light] %s → %s\n", pin, lightState[idx] ? "ON" : "OFF");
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
