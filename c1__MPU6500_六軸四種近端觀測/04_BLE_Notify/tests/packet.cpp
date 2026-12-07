#include "../MPU6500_BLE/Frame.h"
#include <cassert>
#include <cstring>
int main(){
  uint8_t buf[18]={};
  const int16_t raw[6]={0,0,16384,131,-131,-32768};
  const uint8_t known[18]={1,1,0x78,0x56,0x34,0x12,0,0,0,0,0,0x40,0x83,0,0x7d,0xff,0,0x80};
  assert(encodeImuFrame(buf,0x12345678,raw)==18);
  assert(std::memcmp(buf,known,18)==0);
  assert(encodeImuFrame(buf,7,nullptr)==6);
  const uint8_t missing[6]={1,0,7,0,0,0};
  assert(std::memcmp(buf,missing,6)==0);
}
