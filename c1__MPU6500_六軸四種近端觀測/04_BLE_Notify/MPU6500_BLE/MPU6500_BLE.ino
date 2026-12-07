#include <Arduino.h>
#include <Wire.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <atomic>
#include "Frame.h"

constexpr int SDA_PIN = 13, SCL_PIN = 14;
constexpr uint32_t SAMPLE_MS = 100, RETRY_MS = 1000;
const char *const SVC = "6f650001-7213-4608-b695-ebb7fc97d5a0";
const char *const DATA = "6f650002-7213-4608-b695-ebb7fc97d5a0";
BLECharacteristic *output = nullptr;
BLEAdvertising *advertising = nullptr;
std::atomic<bool> connected{false}, restartAdv{false};
uint8_t address = 0;
uint32_t lastProbe = 0, lastFrame = 0, sequence = 0;
bool i2cReady = false;

class Link : public BLEServerCallbacks {
  void onConnect(BLEServer *) override { connected.store(true); }
  void onDisconnect(BLEServer *) override {
    connected.store(false);
    restartAdv.store(true);
  }
};

bool readRegs(uint8_t addr, uint8_t reg, uint8_t *p, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, len, true) != len) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (size_t i = 0; i < len; ++i) p[i] = Wire.read();
  return true;
}
bool writeReg(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr); Wire.write(reg); Wire.write(val);
  return Wire.endTransmission() == 0;
}
uint8_t probe() {
  if (!i2cReady) return 0;
  bool found = false;
  for (uint8_t a = 0x68; a <= 0x69; ++a) {
    uint8_t id;
    if (!readRegs(a, 0x75, &id, 1)) continue;
    found = true;
    if (id != 0x70) {
      Serial.printf("I2C 0x%02X WHO_AM_I=0x%02X (expected 0x70)\n", (unsigned)a, (unsigned)id);
      continue;
    }
    if (writeReg(a, 0x6B, 1) && writeReg(a, 0x6C, 0) &&
        writeReg(a, 0x1A, 3) && writeReg(a, 0x1B, 0) &&
        writeReg(a, 0x1C, 0) && writeReg(a, 0x1D, 3)) {
      Serial.printf("MPU-6500 ready at 0x%02X\n", (unsigned)a);
      return a;
    }
    Serial.println("MPU configuration failed");
  }
  if (!found) Serial.println("No MPU reply at I2C 0x68/0x69");
  return 0;
}
int16_t word(const uint8_t *p) {
  return static_cast<int16_t>((uint16_t(p[0]) << 8) | p[1]);
}
bool readAxes(int16_t *values) {
  uint8_t bytes[14];
  if (!readRegs(address, 0x3B, bytes, sizeof bytes)) return false;
  for (size_t i = 0; i < 3; ++i) {
    values[i] = word(bytes + 2 * i);
    values[3 + i] = word(bytes + 8 + 2 * i);
  }
  return true;
}
void setup() {
  Serial.begin(115200);
  i2cReady = Wire.begin(SDA_PIN, SCL_PIN, 100000);
  if (!i2cReady) Serial.println("I2C init failed");
  const unsigned suffix = (ESP.getEfuseMac() >> 24) & 0xFFFFFF;
  char name[24];
  snprintf(name, sizeof name, "MPU6500-%06X", suffix);
  BLEDevice::init(name);
  BLEServer *server = BLEDevice::createServer();
  server->setCallbacks(new Link());
  BLEService *service = server->createService(SVC);
  output = service->createCharacteristic(DATA, BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  output->addDescriptor(new BLE2902());
  uint8_t initial[18];
  output->setValue(initial, encodeImuFrame(initial, 0, nullptr));
  service->start();
  advertising = BLEDevice::getAdvertising();
  BLEAdvertisementData ad, scan;
  ad.setFlags(0x06);
  ad.setCompleteServices(BLEUUID(SVC));
  scan.setName(name);
  advertising->setAdvertisementData(ad);
  advertising->setScanResponseData(scan);
  advertising->setScanResponse(true);
  advertising->start();
  Serial.printf("BLE: %s\n", name);
  lastProbe = millis() - RETRY_MS;
}
void loop() {
  const uint32_t now = millis();
  if (restartAdv.exchange(false)) advertising->start();
  if (!address && now - lastProbe >= RETRY_MS) {
    lastProbe = now;
    address = probe();
    if (address) lastFrame = millis();
  }
  if (uint32_t(millis() - lastFrame) >= SAMPLE_MS) {
    lastFrame = millis();
    uint8_t frame[18];
    int16_t values[6];
    const bool valid = address && readAxes(values);
    if (address && !valid) {
      Serial.println("MPU read failed, retrying");
      address = 0;
      lastProbe = lastFrame;
    }
    const size_t length = encodeImuFrame(frame, ++sequence, valid ? values : nullptr);
    output->setValue(frame, length);
    if (connected.load()) output->notify();
  }
  delay(3);
}
