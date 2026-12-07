#include <Arduino.h>
#include <WiFi.h>
#include <WiFiManager.h>

// CYD 已配置 TFT_eSPI 的話，改成 1 即可顯示狀態；一般 ESP32 用 0。
#define USE_CYD_TFT 0
#if USE_CYD_TFT
#include <TFT_eSPI.h>
TFT_eSPI tft;
#endif

// 原版 ESP32/CYD：GPIO0 是 BOOT。有不同板型就改腳位。
// 開機或按 RESET 時不要按住 BOOT；程式跑起來後才長按。
constexpr int CONFIG_BUTTON_PIN = 0;
constexpr uint32_t HOLD_MS = 1000;
const char PORTAL_PASSWORD[] = "Setup9284";  // 示範用，部署時請換成每台自己的密碼。
char portalName[24];
uint32_t pressedAt = 0;
bool armed = false;
bool pressing = false;
bool lastConnected = false;

void showStationStatus() {
  bool connected = WiFi.status() == WL_CONNECTED;
  lastConnected = connected;
  Serial.println(connected ? "Wi-Fi connected" : "Wi-Fi not connected");
  if (connected) {
    Serial.printf("SSID: %s\n", WiFi.SSID().c_str());
    Serial.print("LAN IP: ");
    Serial.println(WiFi.localIP());
  }
  Serial.println("Hold BOOT for 1 s (after startup), or send p, to configure.");
#if USE_CYD_TFT
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(12, 16);
  tft.println("WiFiManager");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(12, 52);
  tft.println(connected ? "Wi-Fi connected" : "Wi-Fi not connected");
  if (connected) {
    String ssid = WiFi.SSID();
    tft.println(ssid);
    tft.println(WiFi.localIP().toString());
  }
  tft.setCursor(12, 180);
  tft.println("Hold BOOT 1 s to set Wi-Fi");
#endif
}

void showPortal(WiFiManager*) {
  Serial.printf("\nJoin setup Wi-Fi: %s\n", portalName);
  Serial.print("Browser: http://");
  Serial.println(WiFi.softAPIP());
#if USE_CYD_TFT
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.setCursor(12, 16);
  tft.println("Wi-Fi setup");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setCursor(12, 52);
  tft.println("Join this setup network:");
  tft.println(portalName);
  tft.println("Open in the browser:");
  tft.print("http://");
  tft.println(WiFi.softAPIP().toString());
  tft.println("Portal timeout: 180 s");
#endif
}

void openPortal() {
  // startConfigPortal() 由使用者觸發，不必先刪除目前的 Wi-Fi 設定。
  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setSaveConnectTimeout(15);
  wm.setConfigPortalTimeout(180);
  wm.setAPCallback(showPortal);
  bool configured = wm.startConfigPortal(portalName, PORTAL_PASSWORD);
  Serial.println(configured ? "Portal completed." : "Portal ended without confirming new settings.");
  showStationStatus(); // 顯示實際連線；退出或逾時不算換網成功。
}

bool longPressDetected() {
  if (digitalRead(CONFIG_BUTTON_PIN) == HIGH) {
    armed = true;
    pressing = false;
    return false;
  }
  // 每次長按只觸發一次。開機後要先看到放開才開始接受按鍵。
  if (!armed) return false;
  if (!pressing) {
    pressing = true;
    pressedAt = millis();
    return false;
  }
  if (millis() - pressedAt < HOLD_MS) return false;
  armed = false;
  pressing = false;
  return true;
}

void setup() {
  Serial.begin(115200);
  pinMode(CONFIG_BUTTON_PIN, INPUT_PULLUP);
#if USE_CYD_TFT
  tft.init();
  tft.setRotation(1);
  tft.setTextSize(2);
#endif
  snprintf(portalName, sizeof portalName, "ESP32-%06lX",
           (unsigned long)(ESP.getEfuseMac() & 0xFFFFFFULL));
  WiFi.mode(WIFI_STA);
  WiFi.begin();  // 讀取既有設定嘗試連線，本範例不在開機時自動開熱點。
  showStationStatus();
}

void loop() {
  bool serialRequest = false;
  for (int i = 0; i < 16 && Serial.available(); ++i) {
    const int c = Serial.read();
    if (c == 'p' || c == 'P') serialRequest = true;
  }
  if (longPressDetected() || serialRequest) openPortal();

  if ((WiFi.status() == WL_CONNECTED) != lastConnected) showStationStatus();
  delay(15);
}
