/*
  ============================================================
  PROJECT BEACON — ESP32 Firmware (Floor 1)
  Custom Server Edition (Blynk library removed)
  By Omkar Maind & Daksh Kalbande, Class 9B
  ============================================================

  FLASH THIS ON THE FLOOR 1 BOARD.
  This build supports Phoenix light control and temperature/humidity reporting.
  Floor 1 has no fire or motion sensors, so those values are sent as none/normal.

  Pin map for Floor 1:
    DHT11    -> GPIO 4
    Classroom 1 LED -> GPIO 13
    Classroom 2 LED -> GPIO 12
    Classroom 3 LED -> GPIO 14
    Classroom 4 LED -> GPIO 27
    Classroom 5 LED -> GPIO 26
    Classroom 6 LED -> GPIO 25
  ============================================================
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <DHT.h>

// ============================================================
// ⚙️  CONFIGURE THESE BEFORE FLASHING
// ============================================================

#define FLOOR         1          // 1 or 2 — this is Floor 1 firmware
#define WIFI_SSID     "STEAMLAB"        // ← CHANGE THIS
#define WIFI_PASS     "11111111"    // ← CHANGE THIS

#define SERVER_IP     "192.168.137.71"         // ← CHANGE THIS
#define SERVER_PORT   3000

// ============================================================
// PIN DEFINITIONS
// ============================================================

#define DHT_PIN       4
#define DHT_TYPE      DHT11

const int LIGHT_PINS[6] = {13, 12, 14, 27, 26, 25};
// index 0 = V10 (room 1), 1 = V11 (room 2), ... 5 = V15 (room 6)

DHT dht(DHT_PIN, DHT_TYPE);

// ============================================================
// STATE
// ============================================================

bool lightState[6]     = {false};
bool buzzerActive      = false;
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

  dht.begin();
  for (int i = 0; i < 6; i++) {
    pinMode(LIGHT_PINS[i], OUTPUT);
    digitalWrite(LIGHT_PINS[i], LOW);
  }

  snprintf(serverBase, sizeof(serverBase), "http://%s:%d", SERVER_IP, SERVER_PORT);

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

  if (now - lastDataSend >= 2000) {
    lastDataSend = now;
    sendSensorData();
  }

  if (now - lastCommandPoll >= 1000) {
    lastCommandPoll = now;
    pollCommands();
  }

  if (buzzerActive && now - lastBuzzerTime >= 10000) {
    buzzerActive = false;
  }
}

// ============================================================
// SEND SENSOR DATA
// POST /esp32/data
// ============================================================

void sendSensorData() {
  float temp     = dht.readTemperature();
  float humidity = dht.readHumidity();
  int   smoke    = 0;
  bool  flame    = false;
  bool  motion   = false;

  bool dhtOk = !isnan(temp) && !isnan(humidity);
  if (!dhtOk) {
    Serial.println("[Sensor] DHT read failed, retrying.");
    delay(250);
    temp     = dht.readTemperature();
    humidity = dht.readHumidity();
    dhtOk = !isnan(temp) && !isnan(humidity);
  }

  if (!dhtOk) {
    Serial.println("[Sensor] DHT still failed, sending last known or defaults.");
    temp = isnan(temp) ? 0.0 : temp;
    humidity = isnan(humidity) ? 0.0 : humidity;
  }

  String fireStatus = "normal";

  StaticJsonDocument<256> doc;
  doc["floor"]       = FLOOR;
  if (!isnan(temp))    doc["temp"]     = temp;
  if (!isnan(humidity))doc["humidity"] = humidity;
  doc["smoke"]       = smoke;
  doc["flame"]       = flame ? 1 : 0;
  doc["motion"]      = motion ? 1 : 0;
  doc["fire_status"] = fireStatus;

  String payload;
  serializeJson(doc, payload);

  char url[128];
  snprintf(url, sizeof(url), "%s/esp32/data", serverBase);

  HTTPClient http;
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(payload);

  if (code > 0) {
    Serial.printf("[Data] Sent → T:%.1f H:%.0f Smoke:%d Motion:%d Fire:%s\n",
      temp, humidity, smoke, motion ? 1 : 0, fireStatus.c_str());
  } else {
    Serial.printf("[Data] POST failed: %d\n", code);
  }
  http.end();
}

// ============================================================
// POLL FOR COMMANDS (light on/off from dashboard/Phoenix)
// GET /esp32/commands/:floor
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
