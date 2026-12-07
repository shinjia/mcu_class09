#pragma once
#include <stdint.h>
namespace desk {
inline bool leap(int y){return y%4==0 && (y%100!=0 || y%400==0);}
inline int days(int y,int m){
  const int n[]={31,28,31,30,31,30,31,31,30,31,30,31};
  return m>=1&&m<=12 ? n[m-1]+(m==2&&leap(y)) : 0;
}
// Gregorian calendar, Sunday = 0. Valid for years >= 1.
inline int weekday(int y,int m,int day){
  const int offsets[]={0,3,2,5,0,3,5,1,4,6,2,4};
  if(m<3) --y;
  return (y+y/4-y/100+y/400+offsets[m-1]+day)%7;
}
inline void stepMonth(int& y,int& m,int dir){
  m+=dir;
  if(m==0){--y;m=12;} else if(m==13){++y;m=1;}
}
struct Countdown {
  uint32_t remaining=60000, anchor=0, preset=60000;
  bool running=false, done=false;
  void select(uint32_t ms,uint32_t now){preset=remaining=ms;anchor=now;running=true;done=false;}
  void tick(uint32_t now){
    if(!running)return;
    uint32_t dt=now-anchor;anchor=now;
    if(dt>=remaining){remaining=0;running=false;done=true;}
    else remaining-=dt;
  }
  void reset(){running=false;done=false;remaining=preset;}
  void toggle(uint32_t now){
    if(running){tick(now);running=false;}
    else if(done){select(preset,now);}
    else {anchor=now;running=true;}
  }
  unsigned seconds() const{return (remaining+999)/1000;}
};
struct Stopwatch {
  uint32_t elapsed=0, anchor=0;
  bool running=false;
  void tick(uint32_t now){
    if(!running)return;
    uint32_t dt=now-anchor;anchor=now;
    constexpr uint32_t limit=359999990UL;
    if(dt>=limit-elapsed){elapsed=limit;running=false;}else elapsed+=dt;
  }
  void toggle(uint32_t now){if(running){tick(now);running=false;}else{anchor=now;running=true;}}
  void reset(){elapsed=0;running=false;}
};
}

