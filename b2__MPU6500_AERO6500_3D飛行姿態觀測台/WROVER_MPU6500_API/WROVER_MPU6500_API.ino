#include <Arduino.h>
#include <cstring>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>

// ESP32-WROVER-DEV: confirm IO13/IO14 are exposed; do not use SD/JTAG with these pins.
constexpr int SDA_PIN = 13, SCL_PIN = 14;
// Fill in your 2.4 GHz lab network before uploading. Do not share real passwords in source files.
constexpr char WIFI_SSID[] = "YOUR_2_4G_SSID";
constexpr char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";
constexpr uint32_t WIFI_RETRY_MS = 15000;
constexpr uint32_t SAMPLE_MS = 50, RETRY_MS = 1000;
WebServer server(80);
uint8_t imu = 0;
uint32_t lastWiFiAttempt = 0;
bool wifiConfigured = false;
bool i2cReady = false, valid = false, webReady = false;
uint32_t lastSample = 0, lastRetry = 0, seq = 0;
const char *reason = "starting";
float axis[6] = {};



bool readRegs(uint8_t address, uint8_t reg, uint8_t *buf, size_t n) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(address,n,true) != n) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (size_t i=0;i<n;++i) buf[i]=Wire.read();
  return true;
}

bool writeReg(uint8_t address,uint8_t reg,uint8_t value) {
  Wire.beginTransmission(address);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission()==0;
}

void trySensor() {
  reason="no_reply";
  for(uint8_t a=0x68;a<=0x69;++a) {
    uint8_t id=0;
    if(!readRegs(a,0x75,&id,1)) continue;
    if(id!=0x70) {
      reason="wrong_id";
      Serial.printf("I2C 0x%02X returned WHO_AM_I=0x%02X (need 0x70)\n", (unsigned)a,(unsigned)id);
      continue;
    }
    if(writeReg(a,0x6B,0x01) && writeReg(a,0x6C,0x00) &&
       writeReg(a,0x1A,0x03) && writeReg(a,0x1B,0x00) &&
       writeReg(a,0x1C,0x00) && writeReg(a,0x1D,0x03)) {
      imu=a;
      lastSample=millis();  // Give the newly awakened sensor time to settle.
      Serial.printf("MPU-6500 ready at 0x%02X\n",(unsigned)a);
      return;
    }
    reason="config";
    break;
  }
  Serial.println(reason);
}

int16_t wordAt(const uint8_t *buf, size_t offset) {
  return static_cast<int16_t>((uint16_t(buf[offset])<<8)|buf[offset+1]);
}

void sampleIMU() {
  uint8_t b[14];
  if(!readRegs(imu,0x3B,b,sizeof b)) {
    valid=false; imu=0; reason="read_error"; lastRetry=millis();
    Serial.println(reason);
    return;
  }
  for(size_t i=0;i<3;++i) {
    axis[i]=wordAt(b,2*i)/16384.0f;
    axis[i+3]=wordAt(b,8+2*i)/131.0f;
  }
  ++seq;
  valid=true;
}

bool allowOrigin() {
  const String origin = server.header("Origin");
  server.sendHeader("Vary", "Origin");
  if (origin.isEmpty()) return true; // Direct URL in the browser or diagnostic client.
  if (origin != "http://127.0.0.1:8080" && origin != "http://localhost:8080" &&
      origin != "http://127.0.0.1" && origin != "http://localhost") return false;
  server.sendHeader("Access-Control-Allow-Origin", origin);
  return true;
}

void preflight() {
  if (!allowOrigin()) { server.send(403, "text/plain", "Origin not allowed"); return; }
  server.sendHeader("Access-Control-Allow-Methods", "GET, OPTIONS");
  if (server.header("Access-Control-Request-Private-Network") == "true")
    server.sendHeader("Access-Control-Allow-Private-Network", "true");
  server.send(204, "text/plain", "");
}

void sendSample() {
  if (!allowOrigin()) { server.send(403, "text/plain", "Origin not allowed"); return; }
  char json[300];
  const uint32_t now=millis();
  if(valid && uint32_t(now-lastSample)<250) {
    snprintf(json,sizeof json,
      "{\"ok\":true,\"address\":%u,\"seq\":%lu,\"uptime_ms\":%lu,\"values\":[%.4f,%.4f,%.4f,%.3f,%.3f,%.3f]}",
      (unsigned)imu,(unsigned long)seq,(unsigned long)now,axis[0],axis[1],axis[2],axis[3],axis[4],axis[5]);
  } else {
    snprintf(json,sizeof json,"{\"ok\":false,\"uptime_ms\":%lu,\"error\":\"%s\"}",
      (unsigned long)now,valid?"starting":reason);
  }
  server.sendHeader("Cache-Control","no-store");
  server.send(200,"application/json",json);
}

void startWiFiAttempt() {
  lastWiFiAttempt = millis();
  Serial.print("Connecting to Wi-Fi: ");
  Serial.println(WIFI_SSID);  // Never print the password.
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void serviceWiFi(uint32_t now) {
  if (!wifiConfigured) return;
  if (WiFi.status() == WL_CONNECTED) {
    if (!webReady) {
      server.begin();
      webReady = true;
      Serial.print("ESP32 IP: ");
      Serial.println(WiFi.localIP());
      Serial.print("API URL: http://");
      Serial.print(WiFi.localIP());
      Serial.println("/api/imu");
    }
    return;
  }
  if (webReady) {
    server.stop();
    webReady = false;
    Serial.println("Wi-Fi disconnected; reconnecting.");
    startWiFiAttempt();
  } else if (uint32_t(now - lastWiFiAttempt) >= WIFI_RETRY_MS) {
    Serial.printf("Wi-Fi not connected (status %d). Check SSID, password and 2.4 GHz. Retrying.\n",
                  int(WiFi.status()));
    startWiFiAttempt();
  }
}

void setup() {
  Serial.begin(115200);
  i2cReady=Wire.begin(SDA_PIN,SCL_PIN,100000);
  if (!i2cReady) { reason="i2c_init"; Serial.println(reason); }
  const char *headers[]={"Origin","Access-Control-Request-Private-Network"};
  server.collectHeaders(headers,2);
  server.on("/api/imu",HTTP_GET,sendSample);
  server.on("/api/imu",HTTP_OPTIONS,preflight);
  server.on("/",HTTP_GET,[]{server.send(200,"text/plain","MPU-6500 API only. Open the external dashboard on your computer; JSON: /api/imu");});

  wifiConfigured = WIFI_SSID[0] && strcmp(WIFI_SSID, "YOUR_2_4G_SSID") != 0 &&
                   strcmp(WIFI_PASSWORD, "YOUR_WIFI_PASSWORD") != 0;
  if (wifiConfigured) {
    WiFi.persistent(false);  // Do not replace any older saved router credentials.
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);  // Retry only through serviceWiFi().
    startWiFiAttempt();
  } else {
    Serial.println("Set WIFI_SSID and WIFI_PASSWORD at the top of the sketch, then upload again.");
  }
  lastRetry=millis()-RETRY_MS;
}

void loop() {
  const uint32_t now=millis();
  if(i2cReady) {
    if(!imu && uint32_t(now-lastRetry)>=RETRY_MS){lastRetry=now;trySensor();}
    else if(imu && uint32_t(now-lastSample)>=SAMPLE_MS){lastSample=now;sampleIMU();}
  }
  serviceWiFi(millis());
  if(webReady) server.handleClient();
  delay(1);
}
