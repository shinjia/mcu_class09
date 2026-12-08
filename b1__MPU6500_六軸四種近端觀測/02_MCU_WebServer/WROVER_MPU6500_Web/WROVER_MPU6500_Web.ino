#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>

// ESP32-WROVER-DEV: confirm IO13/IO14 are exposed; do not use SD/JTAG with these pins.
constexpr int SDA_PIN = 13, SCL_PIN = 14;
constexpr char AP_PASSWORD[] = "mpu6500lab";  // Demo access point only, not a router password.
constexpr uint32_t SAMPLE_MS = 50, RETRY_MS = 1000;
WebServer server(80);
char apName[28];
uint8_t imu = 0;
bool i2cReady = false, valid = false, webReady = false;
uint32_t lastSample = 0, lastRetry = 0, seq = 0;
const char *reason = "starting";
float axis[6] = {};

const char PAGE[] PROGMEM = R"MPU(
<!doctype html><html lang="zh-Hant"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>MPU-6500 六軸觀測台</title>
<style>
*{box-sizing:border-box}body{max-width:900px;margin:32px auto;padding:0 16px;background:#101820;color:#eef5fc;font:16px system-ui}
h1,h2{margin:0 0 8px}h2{font-size:18px}p{color:#bad0df;margin:8px 0}
section{background:#192733;border:1px solid #2d4657;border-radius:16px;margin:16px 0;padding:16px}
.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin:10px 0}
.card{background:#101b24;border-radius:10px;padding:10px 8px;color:#b9cbd8}
b{display:block;color:#fff;font:700 clamp(18px,5vw,28px) ui-monospace,monospace}
canvas{display:block;width:100%;height:158px}#status{color:#ffe2a3;min-height:24px}
button{cursor:pointer;border:1px solid #557486;background:#213747;color:#fff;border-radius:8px;padding:7px 12px}
</style>
<h1>MPU-6500 六軸觀測台</h1>
<p>三軸加速度與三軸角速度 · 最近 10 秒 · 網頁約每秒更新 10 次</p>
<p id="status" role="status">正在連接…</p>
<button id="clear" type="button">清除曲線</button>
<section><h2>加速度（g）</h2><div class="grid" id="accel"></div>
<canvas id="g1" aria-label="三軸加速度折線圖"></canvas></section>
<section><h2>角速度（°/s）</h2><div class="grid" id="gyro"></div>
<canvas id="g2" aria-label="三軸角速度折線圖"></canvas></section>
<p>平放時，朝上的軸約為 1 g。快速轉動時看角速度尖峰，停住後應回到接近 0。</p>
<script>
'use strict';
const byId=id=>document.getElementById(id);
const colors=['#69e7cd','#ffb767','#9ab6ff'];
const names=['AX','AY','AZ','GX','GY','GZ'];
const cards=names.map((name,i)=>{
  const box=document.createElement('div');
  box.className='card'; box.style.borderTop='3px solid '+colors[i%3];
  box.textContent=name;
  const v=document.createElement('b'); v.textContent='—';
  box.append(v); byId(i<3?'accel':'gyro').append(box);
  return v;
});
const hints={
  starting:'正在初始化感測器…',
  i2c_init:'I²C 無法啟動：請確認 GPIO13／14。',
  no_reply:'MPU 沒回應：請檢查 3V3、GND、SDA、SCL 與 CS 模式。',
  wrong_id:'I²C 有回應，但晶片識別碼不是 MPU-6500 的 0x70。',
  config:'找到 MPU-6500，但寫入設定失敗。',
  read_error:'MPU 讀取失敗，正在重試。'
};
const history=[];
let lastSeq=null, lastUptime=null;
const windowMs=10000;

function chart(id,offset,floor,t) {
  const canvas=byId(id), ctx=canvas.getContext('2d');
  const r=canvas.getBoundingClientRect();
  const dpr=Math.min(window.devicePixelRatio||1,2);
  const w=Math.round(r.width), h=Math.round(r.height);
  if(w<80||h<60)return;
  const px=Math.round(w*dpr), py=Math.round(h*dpr);
  if(canvas.width!==px||canvas.height!==py){canvas.width=px;canvas.height=py;}
  ctx.setTransform(dpr,0,0,dpr,0,0);
  ctx.clearRect(0,0,w,h);
  const left=46,right=w-10,top=12,bottom=h-24;
  let range=floor;
  for(const p of history)if(p.v)for(let i=0;i<3;i++)
    range=Math.max(range,Math.abs(p.v[offset+i]));
  range=range>floor?Math.ceil(range/(offset?10:0.5))*(offset?10:0.5):floor;
  const x=s=>left+(right-left)*(1-(t-s)/windowMs);
  const y=v=>top+(bottom-top)*(1-v/range)/2;
  ctx.font='11px system-ui'; ctx.strokeStyle='#345264'; ctx.fillStyle='#b9cbd8';
  for(const value of [range,0,-range]){
    ctx.beginPath();ctx.moveTo(left,y(value));ctx.lineTo(right,y(value));ctx.stroke();
    ctx.fillText(String(value),3,y(value)+4);
  }
  ctx.fillText('−10 s',left,h-5);ctx.fillText('現在',right-29,h-5);
  ctx.save();ctx.beginPath();ctx.rect(left,top,right-left,bottom-top);ctx.clip();
  for(let i=0;i<3;i++){
    ctx.beginPath();ctx.strokeStyle=colors[i];ctx.lineWidth=2;
    let pen=false;
    for(const p of history){
      if(!p.v){pen=false;continue;}
      const xx=x(p.t), yy=y(p.v[offset+i]);
      if(pen)ctx.lineTo(xx,yy);else ctx.moveTo(xx,yy);
      pen=true;
    }
    ctx.stroke();
  }
  ctx.restore();
}
function render(){
  const t=performance.now();
  while(history.length&&history[0].t<t-windowMs)history.shift();
  chart('g1',0,1.5,t); chart('g2',3,10,t);
}
byId('clear').onclick=()=>{history.length=0;render();};
window.addEventListener('resize',render);
function unavailable(message){
  cards.forEach(v=>{v.textContent='—';});
  if(history.length&&history[history.length-1].v)history.push({t:performance.now(),v:null});
  byId('status').textContent=message;
}
async function update(){
  const ctrl=new AbortController(), timeout=setTimeout(()=>ctrl.abort(),800);
  try{
    const res=await fetch('/api/imu',{cache:'no-store',signal:ctrl.signal});
    if(!res.ok)throw Error('HTTP '+res.status);
    const d=await res.json();
    if(lastUptime!==null&&d.uptime_ms<lastUptime){history.length=0;lastSeq=null;}
    lastUptime=d.uptime_ms;
    if(!d.ok)unavailable(hints[d.error]||'感測器尚未就緒。');
    else if(!Array.isArray(d.values)||d.values.length!==6||!d.values.every(Number.isFinite))
      throw Error('bad sample');
    else{
      byId('status').textContent='即時讀取中 · I²C 0x'+d.address.toString(16).toUpperCase();
      d.values.forEach((n,i)=>{cards[i].textContent=n.toFixed(i<3?3:2);});
      if(d.seq!==lastSeq){history.push({t:performance.now(),v:d.values});lastSeq=d.seq;}
    }
  }catch{
    unavailable('網頁暫時收不到板子資料。確認裝置仍連著 MPU 熱點。');
  }finally{
    clearTimeout(timeout);render();setTimeout(update,100);
  }
}
update();
</script></html>
)MPU";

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

void sendSample() {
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

void setup() {
  Serial.begin(115200);
  i2cReady=Wire.begin(SDA_PIN,SCL_PIN,100000);
  if(!i2cReady){reason="i2c_init";Serial.println(reason);}
  const uint32_t suffix=uint32_t(ESP.getEfuseMac()>>24)&0xFFFFFF;
  snprintf(apName,sizeof apName,"MPU6500-%06lX",(unsigned long)suffix);
  WiFi.mode(WIFI_AP);
  webReady=WiFi.softAP(apName,AP_PASSWORD);
  if(webReady) {
    Serial.printf("\nWi-Fi: %s\nPassword: %s\nOpen http://",apName,AP_PASSWORD);
    Serial.println(WiFi.softAPIP());
    server.on("/",HTTP_GET,[]{server.send_P(200,"text/html; charset=utf-8",PAGE);});
    server.on("/api/imu",HTTP_GET,sendSample);
    server.begin();
  } else Serial.println("Could not start Wi-Fi access point");
  lastRetry=millis()-RETRY_MS;
}

void loop() {
  const uint32_t now=millis();
  if(i2cReady) {
    if(!imu && uint32_t(now-lastRetry)>=RETRY_MS){lastRetry=now;trySensor();}
    else if(imu && uint32_t(now-lastSample)>=SAMPLE_MS){lastSample=now;sampleIMU();}
  }
  if(webReady) server.handleClient();
  delay(1);
}
