#include <Arduino.h>
#include <Wire.h>

// ESP32-WROVER-DEV: verify pins on your board; leave camera, SD and JTAG unused.
constexpr int SDA_PIN=13, SCL_PIN=14;
constexpr uint32_t SAMPLE_MS=50, RETRY_MS=1000;
uint8_t mpu=0;
bool i2cReady=false;
uint32_t atSample=0, atProbe=0;

bool readRegs(uint8_t addr,uint8_t reg,uint8_t *buf,size_t count) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false)!=0) return false;
  if (Wire.requestFrom(addr,count,true)!=count) {
    while (Wire.available()) Wire.read();
    return false;
  }
  for (size_t i=0;i<count;++i) buf[i]=Wire.read();
  return true;
}
bool writeReg(uint8_t addr,uint8_t reg,uint8_t value) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission()==0;
}
void checkSensor() {
  bool replied=false;
  for (uint8_t a=0x68;a<=0x69;++a) {
    uint8_t id=0;
    if (!readRegs(a,0x75,&id,1)) continue;
    replied=true;
    if (id!=0x70) {
      Serial.printf("I2C 0x%02X WHO_AM_I=0x%02X, expected 0x70\n",(unsigned)a,(unsigned)id);
      continue;
    }
    if (!writeReg(a,0x6B,0x01)) { Serial.println("MPU wake failed"); return; }
    delay(50);
    if (writeReg(a,0x6C,0x00) && writeReg(a,0x1A,0x03) &&
        writeReg(a,0x1B,0x00) && writeReg(a,0x1C,0x00) && writeReg(a,0x1D,0x03)) {
      mpu=a;atSample=millis();return;
    }
    Serial.println("MPU configuration failed");
    return;
  }
  if (!replied) Serial.println("No MPU reply at I2C 0x68/0x69");
}

int16_t axisWord(const uint8_t *p) {
  return static_cast<int16_t>((uint16_t(p[0])<<8)|p[1]);
}
void setup() {
  Serial.begin(115200);
  i2cReady=Wire.begin(SDA_PIN,SCL_PIN,100000);
  atProbe=millis()-RETRY_MS;
}
void loop() {
  const uint32_t now=millis();
  if (!mpu) {
    if (now-atProbe>=RETRY_MS) {
      atProbe=now;
      if (i2cReady) checkSensor();
      else Serial.println("I2C could not start; check SDA/SCL");
    }
  } else if (now-atSample>=SAMPLE_MS) {
    atSample=now;
    uint8_t b[14];
    if (!readRegs(mpu,0x3B,b,sizeof b)) {
      Serial.println("MPU read failed; retrying");
      mpu=0;atProbe=now;
    } else {
      Serial.printf("AX_g:%.3f\tAY_g:%.3f\tAZ_g:%.3f\tGX_dps:%.2f\tGY_dps:%.2f\tGZ_dps:%.2f\n",
                    axisWord(b)/16384.0,axisWord(b+2)/16384.0,axisWord(b+4)/16384.0,
                    axisWord(b+8)/131.0,axisWord(b+10)/131.0,axisWord(b+12)/131.0);
    }
  }
  delay(1);
}
