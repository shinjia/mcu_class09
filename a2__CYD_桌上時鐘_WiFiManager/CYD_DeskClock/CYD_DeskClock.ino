#include <Arduino.h>
#include <SPI.h>
// ESP32 3.3.12: load WiFiManager/WebServer before TFT_eSPI defines FS_NO_GLOBALS.
#include "ClockWifi.h"
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <WiFi.h>
#include <Preferences.h>
#include <time.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "TimeModel.h"

constexpr int RAW_X_MIN=200, RAW_X_MAX=3700, RAW_Y_MIN=240, RAW_Y_MAX=3800;
constexpr bool SWAP_XY=false, FLIP_X=false, FLIP_Y=false;

struct City { const char* name; const char* tz; };
const City cities[]={
  {"TAIPEI","CST-8"}, {"NEW YORK","EST5EDT,M3.2.0/2,M11.1.0/2"},
  {"TOKYO","JST-9"}, {"SEOUL","KST-9"}, {"SINGAPORE","SGT-8"},
  {"LONDON","GMT0BST,M3.5.0/1,M10.5.0/2"},
  {"PARIS","CET-1CEST,M3.5.0/2,M10.5.0/3"},
  {"LOS ANGELES","PST8PDT,M3.2.0/2,M11.1.0/2"},
  {"SYDNEY","AEST-10AEDT,M10.1.0/2,M4.1.0/3"}
};
constexpr int cityCount=sizeof(cities)/sizeof(cities[0]);
const char* daysShort[]={"SUN","MON","TUE","WED","THU","FRI","SAT"};
const uint32_t presets[]={10000,20000,30000,60000,120000,180000};
const char* presetNames[]={"10 SEC","20 SEC","30 SEC","1 MIN","2 MIN","3 MIN"};

class DeskClock {
  TFT_eSPI tft;
  TFT_eSprite s{&tft};
  SPIClass touchBus{HSPI};
  XPT2046_Touchscreen touch{33};
  Preferences prefs;
  desk::Countdown timer;
  desk::Stopwatch watch;
  ClockWifi network;
  ClockWifi::View netView{ClockWifi::Trying, "", ""};
  bool netPage=false, firstPortal=true;
  enum Page { Clocks, Calendar, Timer, Stopwatch };
  Page page=Clocks;
  int city[2]={0,1}, year=2026, month=1, picking=-1;
  bool ready=false, nvs=false, contact=false, fired=false;
  bool dirty=true, hasTime=false, monthFollow=true, wifiUp=false, ntpStarted=false;
  uint32_t touchedAt=0, lastContact=0, lastDraw=0, lastWifiCheck=0;
  int startX=0,startY=0;
  time_t epoch=0;
  tm times[2]{};
  static constexpr uint16_t ink=0xF79E, muted=0xA5F6, bg=0x10C5, card=0x21CA;
  static constexpr uint16_t aqua=0x5FF5, amber=0xFEE6, pink=0xFC51, purple=0xAD9F;
  static constexpr int W=320,H=240;

  void label(const char* str,int x,int y,int font,uint16_t color) {
    s.setTextDatum(MC_DATUM);s.setTextColor(color);s.drawString(str,x,y,font);
  }
  void button(const char* str,int x,int y,int w,int h,uint16_t color,bool active=false){
    s.fillRoundRect(x,y,w,h,8,active?color:card);
    label(str,x+w/2,y+h/2,2,active?bg:color);
  }
  void localClock(time_t stamp,int id,tm& out){
    setenv("TZ",cities[id].tz,1);tzset();
    localtime_r(&stamp,&out);
  }
  void refreshClock(){
    time_t t=time(nullptr);
    bool valid=t>1704067200; // 超過 2024-01-01，避免顯示未校時的 1970。
    if(valid!=hasTime || (valid&&t!=epoch)) {
      hasTime=valid;epoch=t;
      if(valid){
        localClock(t,city[0],times[0]);localClock(t,city[1],times[1]);
        setenv("TZ","UTC0",1);tzset();
        if(monthFollow){year=times[0].tm_year+1900;month=times[0].tm_mon+1;}
      }
      if(page==Clocks||page==Calendar)dirty=true;
    }
  }
  void wifiTick(uint32_t now){
    if(now-lastWifiCheck<500)return;
    lastWifiCheck=now;
    auto current=network.snapshot();
    if (current.stage!=netView.stage || strcmp(current.ip,netView.ip)!=0){
      if (current.stage==ClockWifi::Portal && firstPortal){
        firstPortal=false;
        // Don't interrupt timer/stopwatch use or city selection.
        if(page==Clocks&&picking<0)netPage=true;
      }
      netView=current;dirty=true;
    }
    bool up=netView.stage==ClockWifi::Connected;
    if(up!=wifiUp){wifiUp=up;dirty=true;}
    if(!up)ntpStarted=false;
    if(up&&!ntpStarted){
      configTime(0,0,"time.google.com","pool.ntp.org","time.cloudflare.com");
      ntpStarted=true;
    }
  }
  void monthOfBuild(){
    const char* code="JanFebMarAprMayJunJulAugSepOctNovDec";
    const char* d=__DATE__;
    year=atoi(d+7); if(year<2000)year=2026;
    for(int m=0;m<12;++m) if(strncmp(d,code+3*m,3)==0){month=m+1;break;}
  }
  void tabs(){
    const char* title[]={"CLOCKS","MONTH","TIMER","STOPWATCH"};
    for(int i=0;i<4;i++) button(title[i],4+i*80,204,72,32,aqua,page==i);
  }
  void pickCity(){
    label(picking==0?"CHOOSE LEFT CITY":"CHOOSE RIGHT CITY",160,19,4,aqua);
    for(int n=0;n<cityCount;n++)
      button(cities[n].name,8+(n%3)*103,41+(n/3)*41,98,35,purple,city[picking]==n);
    button("BACK",107,164,106,31,muted);
  }
  void clocks(){
    label("WORLD CLOCK",120,17,4,aqua);
    button(netView.stage==ClockWifi::Portal?"SETUP":"WI-FI",233,4,79,27,amber);
    for(int i=0;i<2;i++){
      int x=8+i*155, c=x+74;
      bool daytime=hasTime&&times[i].tm_hour>=6&&times[i].tm_hour<18;
      uint16_t glow=hasTime?(daytime?amber:purple):muted;
      s.fillRoundRect(x,34,148,134,12,card);
      if(hasTime&&daytime) s.fillCircle(x+130,50,6,amber);
      else if(hasTime){s.fillCircle(x+130,50,6,purple);s.fillCircle(x+133,47,5,card);}
      label(cities[city[i]].name,c,54,2,glow);
      if(hasTime){
        char b[24]; auto& a=times[i];
        snprintf(b,sizeof(b),"%02d:%02d:%02d",a.tm_hour,a.tm_min,a.tm_sec);
        label(b,c,89,4,ink);
        snprintf(b,sizeof(b),"%02d/%02d  %s",a.tm_mon+1,a.tm_mday,daysShort[a.tm_wday]);
        label(b,c,121,2,glow);
      }else{label("--:--:--",c,89,4,ink);}
      label("TAP TO CHANGE",c,151,2,muted);
    }
    const char* status=hasTime?(wifiUp?"CLOCK RUNNING":"OFFLINE / CLOCK RUNNING"):
                         (wifiUp?"WAITING FOR TIME SYNC":"NOT SYNCED / CHECK WI-FI");
    label(status,160,187,2,hasTime?aqua:amber);
  }
  void wifiPanel(){
    label("WI-FI SETUP",160,18,4,aqua);
    button("BACK",8,4,61,28,muted);
    if(netView.stage==ClockWifi::Portal){
      char line[38];
      label("ON PHONE: JOIN THIS WI-FI",160,54,2,muted);
      label(network.apName(),160,77,4,ink);
      snprintf(line,sizeof line,"HOTSPOT KEY: %s",netView.key);
      label(line,160,108,4,amber);
      label("http://192.168.4.1",160,139,4,aqua);
      label("Configure WiFi > choose network > Save",160,169,2,muted);
      label("No internet on setup hotspot is normal.",160,190,2,muted);
      return;
    }
    const char* status="OFFLINE";
    switch(netView.stage){
      case ClockWifi::Trying: status="TRYING SAVED WI-FI";break;
      case ClockWifi::Connected: status="WI-FI CONNECTED";break;
      case ClockWifi::PortalEnded: status="SETUP ENDED / NOT CONNECTED";break;
      case ClockWifi::WorkerError: status="WI-FI TASK DID NOT START";break;
      default: break;
    }
    label(status,160,66,2,wifiUp?aqua:amber);
    if(wifiUp){
      label(netView.ip,160,95,4,ink);
      label(hasTime?"CLOCK RUNNING":"WAITING FOR NTP",160,119,2,muted);
    }else label("Timer and stopwatch work offline.",160,104,2,muted);
    if(netView.stage!=ClockWifi::WorkerError)
      button(wifiUp?"CHANGE WI-FI":"OPEN SETUP",57,147,206,42,aqua);
  }
  void calendar(){
    char buf[24];snprintf(buf,sizeof(buf),"%04d / %02d",year,month);
    label(buf,160,20,4,ink);
    button("<",8,5,54,31,aqua);button(">",258,5,54,31,aqua);
    int start=desk::weekday(year,month,1),n=desk::days(year,month);
    bool current=hasTime&&year==times[0].tm_year+1900&&month==times[0].tm_mon+1;
    for(int i=0;i<7;i++)label(daysShort[i],25+i*45,49,2,i==0||i==6?pink:muted);
    for(int day=1;day<=n;day++){
      int pos=start+day-1,col=pos%7,x=25+col*45,y=69+pos/7*17;
      bool today=current&&day==times[0].tm_mday;
      if(today)s.fillRoundRect(x-15,y-8,30,16,5,aqua);
      snprintf(buf,sizeof(buf),"%d",day);
      label(buf,x,y,1,today?bg:(col==0||col==6?pink:ink));
    }
    label(hasTime?cities[city[0]].name:"NO TIME SYNC",76,180,2,muted);
    button("TODAY",203,165,108,31,aqua,hasTime);
  }
  void timers(){
    label(timer.done?"TIME'S UP":"COUNTDOWN",160,16,4,timer.done?pink:aqua);
    char buf[24]; unsigned t=timer.seconds();
    snprintf(buf,sizeof(buf),"%02u:%02u",t/60,t%60);
    label(buf,160,56,7,timer.done?pink:ink);
    for(int i=0;i<6;i++)button(presetNames[i],8+(i%3)*103,85+(i/3)*34,98,29,amber,timer.preset==presets[i]);
    button(timer.running?"PAUSE":(timer.done?"AGAIN":"START"),12,158,144,34,aqua);
    button("RESET",164,158,144,34,muted);
  }
  void stopwatch(){
    label("STOPWATCH",160,23,4,aqua);
    unsigned long ts=watch.elapsed/1000UL;
    char buf[24];snprintf(buf,sizeof(buf),"%02lu:%02lu:%02lu",ts/3600UL,ts/60UL%60UL,ts%60UL);
    label(buf,160,70,7,ink);
    snprintf(buf,sizeof(buf),".%lu",watch.elapsed/100UL%10UL);
    label(buf,160,115,4,purple);
    label(watch.running?"RUNNING":"PAUSED",160,143,2,muted);
    button(watch.running?"PAUSE":"START",12,158,144,34,aqua);
    button("RESET",164,158,144,34,muted);
  }
  void draw(){
    s.fillSprite(bg);
    if(netPage){wifiPanel();tabs();}
    else if(picking>=0)pickCity();
    else{
      switch(page){
        case Clocks:clocks();break; case Calendar:calendar();break;
        case Timer:timers();break; case Stopwatch:stopwatch();break;
      }
      tabs();
      if(timer.done&&page!=Timer)s.fillCircle(224,208,4,pink);
    }
    s.pushSprite(0,0);
  }
  void hit(int x,int y,uint32_t now){
    if(netPage){
      if(y>=202){netPage=false;page=static_cast<Page>(x/80);}
      else if(x>=8&&x<70&&y<34)netPage=false;
      else if(y>=147&&y<190&&x>=57&&x<263&&netView.stage!=ClockWifi::Portal)
        network.request();
    }else if(picking>=0){
      int col=(x-8)/103,row=(y-41)/41, index=row*3+col;
      if(x>=8&&x<312&&y>=41&&y<158&&col<3&&index<cityCount&&
          (x-8)%103<98&&(y-41)%41<35){
        if(city[picking]!=index){
          city[picking]=index;
          if(nvs)prefs.putUChar(picking==0?"left":"right",index);
          if(picking==0)monthFollow=true;
          epoch=0;refreshClock();
        }
        picking=-1;
      }else if(x>=107&&x<213&&y>=164&&y<195)picking=-1;
    }else if(y>=202){page=static_cast<Page>(x/80);}
    else if(page==Clocks&&x>=233&&y<33){netPage=true;}
    else if(page==Clocks&&y>=34&&y<169){picking=x<160?0:1;}
    else if(page==Calendar){
      if(y<37&&x<64&&(year>1900||month>1)){monthFollow=false;desk::stepMonth(year,month,-1);}
      else if(y<37&&x>=256&&(year<2199||month<12)){monthFollow=false;desk::stepMonth(year,month,1);}
      else if(y>=165&&y<200&&x>=203&&hasTime){monthFollow=true;year=times[0].tm_year+1900;month=times[0].tm_mon+1;}
    }else if(page==Timer){
      if(x>=8&&x<312&&y>=85&&y<148&&(x-8)%103<98&&(y-85)%34<29){
        int i=(y-85)/34*3+(x-8)/103;timer.select(presets[i],now);
      }else if(y>=158&&y<195){if(x<160)timer.toggle(now);else timer.reset();}
    }else if(page==Stopwatch&&y>=158&&y<195){
      if(x<160)watch.toggle(now);else watch.reset();
    }
    dirty=true;
  }
  void touchTick(uint32_t now){
    TS_Point p=touch.getPoint();
    if(p.z>=380){
      lastContact=now;
      if(!contact){
        int x=SWAP_XY?p.y:p.x,y=SWAP_XY?p.x:p.y;
        startX=constrain(map(x,RAW_X_MIN,RAW_X_MAX,0,W-1),0L,319L);
        startY=constrain(map(y,RAW_Y_MIN,RAW_Y_MAX,0,H-1),0L,239L);
        if(FLIP_X)startX=W-1-startX;
        if(FLIP_Y)startY=H-1-startY;
        contact=true;fired=false;touchedAt=now;
      }
      if(!fired&&now-touchedAt>=26){fired=true;hit(startX,startY,now);}
    }else if(contact&&now-lastContact>=55){contact=false;}
  }
public:
  void begin(){
    Serial.begin(115200);tft.init();tft.setRotation(1);pinMode(21,OUTPUT);digitalWrite(21,HIGH);
    tft.fillScreen(bg);
    s.setColorDepth(8);
    if(tft.width()!=W||tft.height()!=H||!s.createSprite(W,H)){
      tft.setTextColor(TFT_WHITE);
      tft.drawString("Check TFT setup / sprite RAM",8,15,2);
      return;
    }
    touchBus.begin(25,39,32,33);touch.begin(touchBus);touch.setRotation(1);
    nvs=prefs.begin("deskclock",false);
    if(nvs){int a=prefs.getUChar("left",0),b=prefs.getUChar("right",1);if(a<cityCount)city[0]=a;if(b<cityCount)city[1]=b;}
    monthOfBuild();ready=true;draw();
    network.begin();
  }
  void tick(){
    if(!ready){delay(50);return;}
    uint32_t now=millis();
    auto oldTimer=timer.seconds();bool wasDone=timer.done;
    timer.tick(now);watch.tick(now);
    if(wasDone!=timer.done||(page==Timer&&oldTimer!=timer.seconds()))dirty=true;
    if(timer.done&&!wasDone)Serial.println("Countdown finished");
    wifiTick(now);refreshClock();touchTick(now);
    if(page==Stopwatch&&watch.running&&now-lastDraw>=100)dirty=true;
    if(dirty&&now-lastDraw>=35){lastDraw=now;dirty=false;draw();}
    delay(5);
  }
};
DeskClock app;
void setup(){app.begin();}
void loop(){app.tick();}
