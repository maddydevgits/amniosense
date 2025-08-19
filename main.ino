/*
  ESP32 + DS18B20 (GPIO4) + Soil Moisture (GPIO35)
  Sends to:
    - https://majestic-minds-api.onrender.com/store?label=temperature&value=...
    - https://majestic-minds-api.onrender.com/store?label=moisture&value=...
  Triggers alert on high fever:
    - https://majestic-minds-api.onrender.com/alert?type=danger&message=...
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// ====== EDIT: WiFi ======
const char* WIFI_SSID = "Amniosense";
const char* WIFI_PASS = "12345678";

// ====== Pins ======
const int PIN_DS18B20 = 4;   // DS18B20 data pin (needs 4.7k pull-up to 3.3V)
const int PIN_SOIL    = 34;  // Soil analog out (ADC1, input-only)

// 1-Wire / Dallas setup
OneWire oneWire(PIN_DS18B20);
DallasTemperature sensors(&oneWire);

// ====== Endpoints ======
const char* URL_TEMP  = "https://majestic-minds-api.onrender.com/store?label=temperature";
const char* URL_SOIL  = "https://majestic-minds-api.onrender.com/store?label=moisture";
const char* URL_ALERT = "https://majestic-minds-api.onrender.com/alert";

// ====== Settings ======
unsigned long SEND_MS = 30000;   // 30s
float TEMP_ALERT_C = 38.0;       // fever threshold (°C)
int   SOIL_DRY_PCT = 25;         // optional dry warning

// Soil calibration (update after measuring)
int SOIL_DRY_RAW = 3200; // sensor in air (example)
int SOIL_WET_RAW = 1200; // sensor fully wet (example)

WiFiClientSecure client;

bool httpsGet(const String& url) {
  client.setInsecure(); // demo only: skip TLS verify
  HTTPClient https;
  if (!https.begin(client, url)) {
    Serial.println("[HTTP] begin failed");
    return false;
  }
  int code = https.GET();
  Serial.printf("[HTTP] GET %s -> %d\n", url.c_str(), code);
  if (code > 0) {
    String payload = https.getString();
    Serial.println(payload);
  }
  https.end();
  return (code >= 200 && code < 300);
}

String urlEncode(const String& s) {
  String out; const char* hex = "0123456789ABCDEF";
  for (size_t i = 0; i < s.length(); i++) {
    unsigned char c = (unsigned char)s[i];
    if (isalnum(c) || c=='-'||c=='_'||c=='.'||c=='~') out += (char)c;
    else if (c==' ') out += "%20";
    else { out += '%'; out += hex[(c>>4)&0xF]; out += hex[c&0xF]; }
  }
  return out;
}

bool sendAlert(const String& type, const String& message) {
  String url = String(URL_ALERT) + "?type=" + urlEncode(type) +
               "&message=" + urlEncode(message);
  return httpsGet(url);
}

int soilPercentFromAdc(int adc) {
  if (SOIL_WET_RAW == SOIL_DRY_RAW) return 0;
  long pct = adc; // dry→0, wet→100
  if (pct < 0) pct = 0; if (pct > 100) pct = 100;
  return (int)adc;
}

void wifiEnsure() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.printf("Connecting to %s ...\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(500); Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("WiFi OK, IP: "); Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi connect FAILED.");
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);

  // ADC config for soil
  analogReadResolution(12);                 // 0..4095
  analogSetPinAttenuation(PIN_SOIL, ADC_11db);

  // DS18B20 init
  sensors.begin();                          // default 12-bit on many libs
  sensors.setWaitForConversion(true);       // blocking read

  wifiEnsure();
}

void loop() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (now - last < SEND_MS) { delay(50); return; }
  last = now;

  // ---- Read DS18B20 (°C) ----
  sensors.requestTemperatures();
  float tempC = sensors.getTempCByIndex(0); // first sensor on the bus
  // If you have multiple DS18B20s, you can use addresses instead.

  // Handle read errors
  if (tempC == DEVICE_DISCONNECTED_C || tempC < -55 || tempC > 125) {
    Serial.println("DS18B20 read error!");
  }

  // ---- Read soil (raw + percentage) ----
  int soil_adc = analogRead(PIN_SOIL);
  int soil_pct = soilPercentFromAdc(soil_adc);

  Serial.printf("Temp: %.2f°C | Soil: adc=%d (~%d%%)\n", tempC, soil_adc, soil_pct);

  // ---- Send to API ----
  wifiEnsure();
  if (WiFi.status() == WL_CONNECTED) {
    httpsGet(String(URL_TEMP) + "&value=" + String(tempC, 2)); // °C
    httpsGet(String(URL_SOIL) + "&value=" + String(soil_pct)); // %
    // Alerts
    if (tempC >= TEMP_ALERT_C) {
      sendAlert("danger", "High Fever Detected this is an alert notification");
    }
    if (soil_pct <= SOIL_DRY_PCT) {
      sendAlert("warning", "Soil moisture low, please water the plant");
    }
  } else {
    Serial.println("WiFi not connected; skipping upload.");
  }
}
