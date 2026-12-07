'use strict';
const UUID='6f650001-7213-4608-b695-ebb7fc97d5a0';
const DATA='6f650002-7213-4608-b695-ebb7fc97d5a0';
const $=id=>document.getElementById(id), status=$('status'), detail=$('detail');
const colors=['#62e3c6','#ffb16a','#a6b7ff'];
const cards=['AX','AY','AZ','GX','GY','GZ'].map((key,i)=>{
  const box=document.createElement('div');box.className='card';box.style.borderTop='3px solid '+colors[i%3];box.textContent=key;
  const v=document.createElement('b'); v.textContent='—';box.append(v);$(i<3?'acc':'gyro').append(box);return v;
});
let device=null, characteristic=null, generation=0, lastValid=0, lastSeq=null, gap=true;
const history=[], windowMs=10000;
function message(s){status.textContent=s;}
function invalid(s){
  cards.forEach(v=>{v.textContent='—';});gap=true;message(s);
}
function notification(e){
  const frame=decodeImuFrame(e.target.value), now=performance.now();
  if(!frame){invalid('收到格式不符的通知。請確認韌體版本。');return;}
  if(!frame.values){invalid('已連線，但 MPU 沒有有效讀值。請檢查 I²C 接線。');lastSeq=frame.seq;return;}
  const discontinuity=lastSeq!==null && ((frame.seq-lastSeq)>>>0)!==1;
  history.push({t:now,v:frame.values,breakBefore:gap||discontinuity});
  gap=false;lastSeq=frame.seq;lastValid=now;
  frame.values.forEach((n,i)=>{cards[i].textContent=n.toFixed(i<3?3:2);});
  message('接收中 · '+(device?.name||'MPU-6500'));
  detail.textContent='封包序號 '+frame.seq+' · 最後收到 '+new Date().toLocaleTimeString();
}
function linkEnded(e){
  if(e.target!==device)return;
  disconnect('BLE 已中斷，請重新選擇裝置。');
}
function disconnect(s){
  ++generation;
  const old=device, ch=characteristic;
  device=null;characteristic=null;lastValid=0;lastSeq=null;
  if(ch)ch.removeEventListener('characteristicvaluechanged',notification);
  if(old){
    old.removeEventListener('gattserverdisconnected',linkEnded);
    if(old.gatt.connected)old.gatt.disconnect();
  }
  invalid(s);$('connect').disabled=!navigator.bluetooth||!window.isSecureContext;
  $('disconnect').disabled=true;
}
$('connect').onclick=async()=>{
  if(!navigator.bluetooth)return;
  const run=++generation;
  history.length=0;lastSeq=null;lastValid=0;gap=true;
  $('connect').disabled=true;
  message('請在瀏覽器選擇板子…');
  try{
    const d=await navigator.bluetooth.requestDevice({filters:[{services:[UUID]}]});
    if(run!==generation)return;
    device=d;d.addEventListener('gattserverdisconnected',linkEnded);
    const server=await d.gatt.connect();
    if(run!==generation){if(d.gatt.connected)d.gatt.disconnect();return;}
    const svc=await server.getPrimaryService(UUID);
    if(run!==generation)return;
    const c=await svc.getCharacteristic(DATA);
    if(run!==generation)return;
    characteristic=c;
    c.addEventListener('characteristicvaluechanged',notification);
    await c.startNotifications();
    if(run!==generation)return;
    $('disconnect').disabled=false;
    if(!lastValid) message('BLE 已連線，等待第一筆有效資料…');
  }catch(err){
    if(run===generation)disconnect(err.name==='NotFoundError'?'沒有選擇裝置。':'無法連線：'+err.message);
  }
};
$('disconnect').onclick=()=>disconnect('已中斷');
$('clear').onclick=()=>{history.length=0;gap=true;};
if(!window.isSecureContext||!navigator.bluetooth){
  $('connect').disabled=true;message('此瀏覽器沒有 Web Bluetooth。請用 Windows Chrome／Edge 開啟 localhost。');
}
function draw(name,offset,min,now){
  const canvas=$(name),r=canvas.getBoundingClientRect(),w=Math.round(r.width),h=Math.round(r.height);
  if(w<80||h<60)return;
  const px=Math.min(window.devicePixelRatio||1,2), wpx=Math.round(w*px),hpx=Math.round(h*px);
  if(canvas.width!==wpx||canvas.height!==hpx){canvas.width=wpx;canvas.height=hpx;}
  const c=canvas.getContext('2d');
  c.setTransform(px,0,0,px,0,0);c.clearRect(0,0,w,h);
  let range=min;
  for(const p of history)for(let i=0;i<3;++i)range=Math.max(range,Math.abs(p.v[offset+i]));
  const step=offset?10:0.5;range=Math.ceil(range/step)*step;
  const l=43,right=w-10,top=12,bottom=h-24;
  const x=t=>l+(right-l)*(1-(now-t)/windowMs), y=v=>top+(bottom-top)*(1-v/range)/2;
  c.font='11px system-ui';c.fillStyle='#c4dce7';c.strokeStyle='#345264';c.lineWidth=1;
  for(const n of [range,0,-range]){c.beginPath();c.moveTo(l,y(n));c.lineTo(right,y(n));c.stroke();c.fillText(String(n),2,y(n)+4);}
  c.fillText('−10 s',l,h-6);c.fillText('現在',right-29,h-6);
  c.save();c.beginPath();c.rect(l,top,right-l,bottom-top);c.clip();
  for(let i=0;i<3;++i){
    c.beginPath();c.strokeStyle=colors[i];c.lineWidth=2;
    let first=true;
    for(const p of history){const a=x(p.t), b=y(p.v[offset+i]);if(first||p.breakBefore)c.moveTo(a,b);else c.lineTo(a,b);first=false;}
    c.stroke();
  }
  c.restore();
}
setInterval(()=>{
  const now=performance.now();
  if(device&&lastValid&&now-lastValid>1300&&!gap)invalid('資料超時，等待新通知。');
  while(history.length&&history[0].t<now-windowMs)history.shift();
  draw('accChart',0,1.5,now);draw('gyroChart',3,10,now);
},100);
