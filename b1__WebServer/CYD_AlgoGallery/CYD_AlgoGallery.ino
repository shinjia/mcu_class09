#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_system.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>
#include <TJpg_Decoder.h>
#include <math.h>
#include <cstdio>
#include "GalleryModel.h"
#include "GalleryWeb.h"
const char WIFI_SSID[]="", WIFI_PASSWORD[]="";
constexpr int W=320,H=192,TOP=22,SDCS=5,TP=33,MAXA=24,MAXP=48;
constexpr bool SWAP_XY=false,FLIP_X=false,FLIP_Y=false;
constexpr unsigned long MAX_UPLOAD=120*1024UL;
TFT_eSPI tft; TFT_eSprite art(&tft); SPIClass mediaBus(HSPI); XPT2046_Touchscreen tp(TP);
WebServer http(80);
Art list[MAXA]; char photos[MAXP][48]; int arts=0,pics=0,ix=0;
char token[7]; bool sdMode=false,fromCard=false,photoMode=false,pauseArt=false,net=false,info=false;
bool pressed=false,ready=false,needDraw=true;
uint32_t released=0,tickAt=0,sceneTime=0,frameAt=0;
File incoming; int upState=0; unsigned long upBytes=0; char tmp[38]={},dest[38]={};
const char* uploadReason="No valid photo received";
const uint16_t palettes[5][5]={
 {0x0966,0x366E,0xAFBF,0x8F4D,0xFE6C},{0x2108,0xF948,0xFBE8,0xFF29,0x363F},
 {0x10A8,0x73FE,0x3EFC,0xB7DA,0xEFDF},{0x080A,0x9B9F,0x2DFF,0xFD8E,0xFFDD},
 {0x098D,0xE3B9,0x47FA,0xA6FF,0xFF50}};
void touchBus(){mediaBus.begin(25,39,32,TP);tp.begin(mediaBus);tp.setRotation(1);}
void closeSD(){if(!sdMode)return;SD.end();mediaBus.end();digitalWrite(SDCS,HIGH);sdMode=false;touchBus();}
bool openSD(){
 if(sdMode)return true;
 mediaBus.end();digitalWrite(TP,HIGH);
 mediaBus.begin(18,19,23,SDCS);sdMode=true;
 if(SD.begin(SDCS,mediaBus,4000000))return true;
 closeSD();return false;
}
void scanPhotos(){
 pics=0;File dir=SD.open("/photos");if(!dir||!dir.isDirectory()){dir.close();return;}
 for(int i=0;i<256&&pics<MAXP;i++){
  File f=dir.openNextFile();if(!f)break;const char* n=f.name();if(n){const char* p=strrchr(n,'/');if(p)n=p+1;}
  if(!f.isDirectory()&&f.size()>0&&f.size()<=MAX_UPLOAD&&galleryName(n)){strcpy(photos[pics++],n);}
  f.close();
 }
 dir.close();
}
void reload(){
 arts=0;fromCard=false;pics=0;
 if(openSD()){
  File f=SD.open("/gallery.csv");char row[101];int n=0;bool overflow=false;
  for(int bytes=0;f&&arts<MAXA;bytes++){
   int c=bytes<8192?f.read():-1;
   if(c=='\n'||c<0){if(!overflow&&n&&bytes<8192){row[n]=0;if(readArt(row,list[arts]))++arts;}n=0;overflow=false;if(c<0)break;}
   else if(n<100&&c>0)row[n++]=static_cast<char>(c);
   else overflow=true;
  }
  f.close();fromCard=arts>0;scanPhotos();closeSD();
 }
 if(!arts){for(const auto& a:defaultArt)list[arts++]=a;}
 if(!pics)photoMode=false;
 ix=0;sceneTime=0;needDraw=true;
}
void showText(const char* s,int x,int y,uint16_t fg){tft.setTextColor(fg,0x18C8);tft.drawString(s,x,y,2);}
void showText(const char* s,int x,int y){showText(s,x,y,TFT_WHITE);}
void chrome(){
 tft.fillRect(0,0,W,TOP,0x18C8);tft.fillRect(0,TOP+H,W,26,0x18C8);
 char b[54];if(photoMode)snprintf(b,sizeof(b),"PHOTO %02d/%02d",ix+1,pics);
 else snprintf(b,sizeof(b),"%02d/%02d   %s",ix+1,arts,list[ix].title);
 showText(b,7,3);showText(net?"WiFi":"OFF",285,3,0x7FF7);
 showText("<",12,219);showText(pauseArt?"PLAY":"PAUSE",42,219);showText(">",105,219);
 showText(photoMode?"ART":"PHOTO",136,219);showText("INFO",199,219);showText("RELOAD",254,219);
}
static uint32_t hash32(uint32_t n){n^=n>>16;n*=0x7feb352du;n^=n>>15;return n;}
void renderArt(){
 const Art& a=list[ix];const uint16_t* p=palettes[a.palette];
 const float t=(sceneTime%240000UL)*(.00045f*a.speed);art.fillSprite(p[0]);
 if(a.mode==LINES){
  const int stride=18-a.density;
  for(int y=14;y<H;y+=stride){
   int last=y;
   for(int x=5;x<W;x+=5){int q=y+int((7+11.f*y/H)*sinf(x*.023f+t+y*.033f)+6*sinf(x*.045f-t*.7f));art.drawLine(x-5,last,x,q,p[1+(y/13)%4]);last=q;}
  }
 }else if(a.mode==BLOCKS){
  int d=5+a.density;
  for(int i=0;i<d;i++)for(int j=0;j<5;j++){
   int x=i*W/d,y=j*H/5,w=(i+1)*W/d-x-3,h=H/5-3;
   int r=3+int(4+3*sinf(t*2+i*.6f+j));art.fillRoundRect(x+2,y+2,w,h,r,p[1+(i*2+j+int(t))%4]);
   if((i+j)%4==0)art.fillCircle(x+w/2,y+h/2,3,p[0]);
  }
 }else if(a.mode==LIGHT){
  for(int i=18;i>=0;i--){int y=80+int(26*sinf(t+i*.05f));art.fillEllipse(160+int(24*sinf(t*.45f)),y,55+i*6,10+i*4,p[1+i/5]);}
  for(int i=0;i<4;i++)art.drawFastHLine(0,150+i*8,W,p[(i+2)%5]);
 }else if(a.mode==PARTICLES){
  for(int i=0;i<18+a.density*8;i++){
   uint32_t h=hash32(i+1337);float u=t*(.53f+(h&15)*.042f)+(h%100)/30.f;
   int x=160+int((23+(h>>8)%127)*cosf(u)),y=96+int((12+(h>>16)%77)*sinf(u));
   art.fillCircle(x,y,1+(h%3),p[1+(h>>3)%4]);
  }
 }else{
  art.fillCircle(160,96,11,p[4]);
  for(int i=1;i<=3+a.density/2;i++){
   int rx=20+i*17,ry=11+i*10;art.drawEllipse(160,96,rx,ry,p[1+i%3]);float q=t*(1.5f-i*.12f)+i;
   art.fillCircle(160+int(rx*cosf(q)),96+int(ry*sinf(q)),3+i%4,p[1+(i+1)%4]);
  }
 }
 art.pushSprite(0,TOP);
}
bool jpegBlock(int16_t x,int16_t y,uint16_t w,uint16_t h,uint16_t* data){
 if(y>=TOP+H||x>=W||y+h>TOP+H||x+w>W||x<0||y<TOP)return false;
 tft.pushImage(x,y,w,h,data);return true;
}
bool validateBlock(int16_t,int16_t,uint16_t,uint16_t,uint16_t*){return true;}
bool jpgSize(const char* path,uint16_t& w,uint16_t& h){
 return TJpgDec.getSdJpgSize(&w,&h,path)==JDR_OK&&w>0&&h>0&&w<=W&&h<=H;
}
void drawPhoto(){
 tft.fillRect(0,TOP,W,H,0x18C8);
 char path[64];snprintf(path,sizeof(path),"/photos/%s",photos[ix]);bool ok=false;
 if(openSD()){uint16_t w=0,h=0;if(jpgSize(path,w,h)){tft.setSwapBytes(true);ok=TJpgDec.drawSdJpg((W-w)/2,TOP+(H-h)/2,path)==JDR_OK;tft.setSwapBytes(false);}closeSD();}
 if(!ok){showText("Cannot display this JPEG",50,95);showText("Use baseline JPEG, max 320 x 192",39,121);}
}
void infoScreen(){
 tft.fillRect(0,TOP,W,H,0x18C8);
 showText("CYD  /  PHOTO TRANSFER",12,34,0xFE8D);
 if(net){
  char ip[50],key[40];snprintf(ip,sizeof(ip),"http://%s/",WiFi.localIP().toString().c_str());snprintf(key,sizeof(key),"Transfer code: %s",token);
  showText(ip,12,62);showText(key,12,86,0x7FF7);
  showText("Phone and CYD: same Wi-Fi",12,116);showText("Leave INFO open during upload",12,140);
 }else{showText("Wi-Fi is offline",12,62);showText("Set Wi-Fi in sketch or use saved network",12,91);}
 showText(fromCard?"Art list: microSD gallery.csv":"Art list: built-in defaults",12,170);
 showText("Tap INFO again to return",12,191);
}
void cleanupUpload(){
 if(incoming)incoming.close();
 if(sdMode&&tmp[0])SD.remove(tmp);
 tmp[0]=dest[0]=0;closeSD();
}
void failUpload(const char* why){uploadReason=why;upState=3;cleanupUpload();}
void uploadChunk(){
 auto& u=http.upload();
 if(u.status==UPLOAD_FILE_START){
  if(upState){failUpload("One photo per request");return;}
  if(!info||!net||http.header("X-Gallery-Key")!=token){failUpload("Open INFO and check the transfer code");return;}
  if(!openSD()){failUpload("microSD not available");return;}
  if(!SD.exists("/photos")&&!SD.mkdir("/photos")){failUpload("Cannot create /photos");return;}
  bool found=false;for(int n=0;n<8&&!found;n++){
   unsigned long id=esp_random();char t[38],d[38];
   snprintf(t,sizeof(t),"/photos/P%08lX.tmp",id);snprintf(d,sizeof(d),"/photos/P%08lX.jpg",id);
   if(!SD.exists(t)&&!SD.exists(d)){strcpy(tmp,t);strcpy(dest,d);found=true;}
  }
  if(!found){failUpload("No free file name");return;}
  incoming=SD.open(tmp,FILE_WRITE);if(!incoming){failUpload("Cannot write file");return;}
  upState=1;upBytes=0;
 }else if(u.status==UPLOAD_FILE_WRITE&&upState==1){
  if(u.currentSize>MAX_UPLOAD-upBytes||incoming.write(u.buf,u.currentSize)!=u.currentSize){failUpload("File too large or SD write error");return;}
  upBytes+=u.currentSize;
 }else if(u.status==UPLOAD_FILE_END&&upState==1){
  incoming.close();uint16_t w=0,h=0;
  if(!upBytes||!jpgSize(tmp,w,h)){failUpload("JPEG must be baseline and at most 320 x 192");return;}
  TJpgDec.setCallback(validateBlock);
  bool decoded=TJpgDec.drawSdJpg(0,0,tmp)==JDR_OK;
  TJpgDec.setCallback(jpegBlock);
  if(!decoded){failUpload("JPEG data could not be decoded");return;}
  upState=2;
 }else if(u.status==UPLOAD_FILE_ABORTED){cleanupUpload();upState=0;}
}
void finishUpload(){
 if(upState!=2){http.send(400,"text/plain; charset=utf-8",uploadReason);cleanupUpload();upState=0;return;}
 if(SD.exists(dest)||!SD.rename(tmp,dest)){http.send(507,"text/plain","Unable to save photo");cleanupUpload();upState=0;return;}
 tmp[0]=0;char name[48];strcpy(name,strrchr(dest,'/')+1);
 scanPhotos();int match=0;while(match<pics&&strcmp(photos[match],name))++match;
 if(match==pics){if(pics==MAXP)--match;else ++pics;strcpy(photos[match],name);}
 cleanupUpload();upState=0;photoMode=true;pauseArt=false;ix=match;info=false;sceneTime=0;needDraw=true;tickAt=millis();
 http.send(200,"text/plain; charset=utf-8",name);
}
void move(int dir){int n=photoMode?pics:arts;if(n>0)ix=(ix+n+dir)%n;sceneTime=0;needDraw=true;}
void input(){
 TS_Point p=tp.getPoint();uint32_t now=millis();
 if(p.z<380){if(now-released>=65)pressed=false;return;}
 released=now;if(pressed)return;pressed=true;
 long x=SWAP_XY?p.y:p.x,y=SWAP_XY?p.x:p.y;
 x=constrain(map(x,200,3700,0,319),0L,319L);y=constrain(map(y,240,3800,0,239),0L,239L);
 if(FLIP_X)x=319-x;
 if(FLIP_Y)y=239-y;
 if(y<214)return;
 if(x>=190&&x<245){
   info=!info;
   if(info)snprintf(token,sizeof(token),"%06lu",static_cast<unsigned long>(esp_random()%1000000UL));
   needDraw=true;return;
 }
 if(x>=245){reload();info=false;tickAt=millis();return;}
 if(info)return;
 if(x<35)move(-1);
 else if(x<95){pauseArt=!pauseArt;needDraw=true;}
 else if(x<130)move(1);
 else if(pics){photoMode=!photoMode;ix=0;sceneTime=0;needDraw=true;}
 else {info=true;snprintf(token,sizeof(token),"%06lu",static_cast<unsigned long>(esp_random()%1000000UL));needDraw=true;}
}
void setup(){
 Serial.begin(115200);tft.init();tft.setRotation(1);pinMode(21,OUTPUT);digitalWrite(21,HIGH);tft.fillScreen(0x18C8);
 art.setColorDepth(8);
 if(tft.width()!=W||tft.height()!=240||!art.createSprite(W,H)){showText("Check TFT setup / sprite memory",8,20);return;}
 pinMode(SDCS,OUTPUT);digitalWrite(SDCS,HIGH);pinMode(TP,OUTPUT);digitalWrite(TP,HIGH);touchBus();
 TJpgDec.setJpgScale(1);TJpgDec.setCallback(jpegBlock);reload();
 if(WIFI_SSID[0])WiFi.persistent(false);
 WiFi.mode(WIFI_STA);WiFi.setAutoReconnect(true);
 if(WIFI_SSID[0])WiFi.begin(WIFI_SSID,WIFI_PASSWORD);else WiFi.begin();
 static const char* keys[]={"X-Gallery-Key"};http.collectHeaders(keys,1);
 http.on("/",HTTP_GET,[]{http.sendHeader("Cache-Control","no-store");http.send_P(200,"text/html; charset=utf-8",galleryWeb);});
 http.on("/upload",HTTP_POST,[]{finishUpload();},[]{uploadChunk();});http.begin();ready=true;tickAt=millis();
}
void loop(){
 if(!ready){delay(100);return;}
 bool up=WiFi.status()==WL_CONNECTED;if(up!=net){net=up;needDraw=true;}
 if(net)http.handleClient();
 if(sdMode)cleanupUpload();
 if(upState)upState=0;
 input();uint32_t now=millis(),delta=now-tickAt;tickAt=now;
 if(!pauseArt&&!info){sceneTime+=delta;if(sceneTime>=1000UL*(photoMode?10:list[ix].seconds))move(1);}
 if(needDraw){chrome();if(info)infoScreen();else if(photoMode)drawPhoto();else renderArt();needDraw=false;frameAt=now;}
 else if(!info&&!photoMode&&!pauseArt&&now-frameAt>=55){frameAt=now;renderArt();}
 delay(4);
}
