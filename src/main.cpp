#include <Arduino.h>
#include <WiFi.h>
#include <MQTT.h>
#include <Arduino_JSON.h>
#include <LiquidCrystal_I2C.h>
#include <HTTPClient.h>
#include <Wire.h>

// WIFI
const char* ssid = "DS LT.3";
const char* password = "districtstuff";

// MQTT
const char* mqtt_server = "sayajuli.cloud.shiftr.io";
const int mqtt_port = 1883;
const char* mqtt_user = "sayajuli";
const char* mqtt_pass = "rUxgZc5DcZZUsAUC";

// API
String base_url = "https://69a2b5e7be843d692bd20a00.mockapi.io/api/v1/containers/";

// OBJECT
WiFiClient net;
MQTTClient client;
LiquidCrystal_I2C lcd(0x27, 16, 2);

// PIN
#define TRIG 5
#define ECHO 18

#define LED_R 13
#define LED_Y 12
#define LED_G 14
#define LED_B 27

// STATE
int containerHeight = 0;
String currentContainerID = "1";

long distance = 0;
float percent = 0;
String level = "UNKNOWN";

bool autoMode = true;
bool pumpManual = false;
bool pumpStatus = false;
bool calibrateMode = false;

// TIMER
unsigned long tSensor = 0;
unsigned long tSend = 0;
unsigned long tConfig = 0;

// ===== SAFE RULE =====
float getSafePercent(int h){
  if (h <= 30) return 0.20;
  else if (h <= 50) return 0.10;
  else if (h <= 100) return 0.02;
  else return 0.01;
}

// ===== SENSOR =====
long readDistance() {
  digitalWrite(TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(TRIG, LOW);

  long duration = pulseIn(ECHO, HIGH, 30000);
  if (duration == 0) return 0;

  return duration * 0.034 / 2;
}

// ===== CONFIG =====
void getConfig() {
  HTTPClient http;
  http.begin(base_url + currentContainerID);

  if (http.GET() == 200) {
    JSONVar data = JSON.parse(http.getString());

    if (JSON.typeof(data) != "undefined") {
      containerHeight = (int)data["height"];
    }
  }
  http.end();
}

// ===== MQTT RECEIVE =====
void messageReceived(String &topic, String &payload) {
  JSONVar data = JSON.parse(payload);
  if (JSON.typeof(data) == "undefined") return;

  if (data.hasOwnProperty("auto")) autoMode = (bool)data["auto"];
  if (data.hasOwnProperty("pump")) pumpManual = (bool)data["pump"];
  if (data.hasOwnProperty("calibrate")) calibrateMode = true;

  if (data.hasOwnProperty("container")) {
    currentContainerID = (const char*)data["container"];
  }
}

// ===== MQTT CONNECT =====
void connectMQTT() {
  while (!client.connected()) {
    if (client.connect("esp32", mqtt_user, mqtt_pass)) {
      client.subscribe("water/control");
    } else delay(2000);
  }
}

// ===== SETUP =====
void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  pinMode(TRIG, OUTPUT);
  pinMode(ECHO, INPUT);

  pinMode(LED_R, OUTPUT);
  pinMode(LED_Y, OUTPUT);
  pinMode(LED_G, OUTPUT);
  pinMode(LED_B, OUTPUT);

  lcd.init();
  lcd.backlight();

  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) delay(500);

  client.begin(mqtt_server, mqtt_port, net);
  client.onMessage(messageReceived);
}

// ===== LOOP =====
void loop() {
  if (!client.connected()) connectMQTT();
  client.loop();

  unsigned long now = millis();

  // SENSOR LOOP
  if (now - tSensor > 500) {
    tSensor = now;

    distance = readDistance();

    // CALIBRATE
    if (calibrateMode) {
      containerHeight = distance;

      JSONVar cal;
      cal["height"] = containerHeight;
      client.publish("water/calibrated", JSON.stringify(cal));

      calibrateMode = false;
    }

    if (containerHeight > 0) {

      // ===== SAFE (BATAS FULL) =====
      float safeDistance = containerHeight * getSafePercent(containerHeight);

      // ===== PERSEN =====
      percent = (distance / (float)containerHeight) * 100.0;

      // ===== LEVEL =====
      if (distance <= safeDistance) {
        level = "FULL";
      }
      else if (percent < 80) {
        level = "MEDIUM";
      }
      else {
        level = "LOW";
      }

      // ===== LED =====
      digitalWrite(LED_R, level == "LOW");
      digitalWrite(LED_Y, level == "MEDIUM");
      digitalWrite(LED_G, level == "FULL");

      // ===== PUMP =====
      if (autoMode && level == "LOW") pumpStatus = true;
      else pumpStatus = pumpManual;

      digitalWrite(LED_B, pumpStatus);

      // ===== LCD =====
      char l1[17];
      char l2[17];

      sprintf(l1, "D:%2dcm %3d%%", distance, (int)percent);
      sprintf(l2, "%-6s P:%d", level.c_str(), pumpStatus);

      lcd.setCursor(0,0);
      lcd.print("                ");
      lcd.setCursor(0,0);
      lcd.print(l1);

      lcd.setCursor(0,1);
      lcd.print("                ");
      lcd.setCursor(0,1);
      lcd.print(l2);

      // DEBUG
      Serial.print("Dist: "); Serial.print(distance);
      Serial.print(" | %: "); Serial.print(percent);
      Serial.print(" | Safe: "); Serial.print(safeDistance);
      Serial.print(" | "); Serial.println(level);
    }
  }

  // MQTT SEND
  if (now - tSend > 2000) {
    tSend = now;

    JSONVar data;
    data["distance"] = distance;
    data["percent"] = percent;
    data["level"] = level;
    data["pump"] = pumpStatus;
    data["auto"] = autoMode;

    client.publish("water/data", JSON.stringify(data));
  }

  // CONFIG
  if (now - tConfig > 10000) {
    tConfig = now;
    getConfig();
  }

  delay(50);
}