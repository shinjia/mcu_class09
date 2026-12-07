#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>

// 設定熱點的示範密碼，不是路由器密碼。使用前可各組自行更換。
const char PORTAL_PASSWORD[] = "Setup9284";
char portalName[24];

void showPortal(WiFiManager*) {
  Serial.printf("\nJoin setup Wi-Fi: %s\n", portalName);
  Serial.print("Browser: http://");
  Serial.println(WiFi.softAPIP());
}

void setup() {
  Serial.begin(115200);
  delay(350);
  snprintf(portalName, sizeof portalName, "ESP32-%06lX",
           (unsigned long)(ESP.getEfuseMac() & 0xFFFFFFULL));
  WiFi.mode(WIFI_STA);
  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setConnectTimeout(15);
  wm.setSaveConnectTimeout(15);
  wm.setConfigPortalTimeout(180);
  wm.setAPCallback(showPortal);

  Serial.println("Trying saved Wi-Fi; portal opens only if needed.");
  if (wm.autoConnect(portalName, PORTAL_PASSWORD) && WiFi.status() == WL_CONNECTED) {
    Serial.printf("Connected to: %s\n", WiFi.SSID().c_str());
    Serial.print("LAN IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Setup ended without connection. Restart the board to try again.");
  }
}

void loop() {
  // 在此放入你的物聯網應用；網路操作前先確認 WiFi.status()。
  delay(50);
}
