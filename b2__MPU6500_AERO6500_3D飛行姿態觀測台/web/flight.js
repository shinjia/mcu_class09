'use strict';
const $=x=>document.getElementById(x),TAU=Math.PI*2,D=Math.PI/180,clamp=(x,a,b)=>Math.max(a,Math.min(b,x)),lerp=(a,b,t)=>a+(b-a)*t,wrap=n=>((n+180)%360+360)%360-180;
const rgba=['#77e8c9','#60baf5','#ffc581'], ink='#e9f4fb', dim='#a4bdcc';
const dot=(a,b)=>a.reduce((s,x,i)=>s+x*b[i],0),cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]],unit=a=>{const m=Math.hypot(...a)||1;return a.map(x=>x/m)},sub=(a,b)=>a.map((x,i)=>x-b[i]);
const qmul=([a,b,c,d],[e,f,g,h])=>[a*e-b*f-c*g-d*h,a*f+b*e+c*h-d*g,a*g-b*h+c*e+d*f,a*h+b*g-c*f+d*e];
function toQ(r,p,y){
 const [cr,cp,cy]=[r,p,y].map(x=>Math.cos(x/2)),[sr,sp,sy]=[r,p,y].map(x=>Math.sin(x/2));
 return [cr*cp*cy+sr*sp*sy,sr*cp*cy-cr*sp*sy,cr*sp*cy+sr*cp*sy,cr*cp*sy-sr*sp*cy];
}
function toE([w,x,y,z]){return [Math.atan2(2*(w*x+y*z),1-2*(x*x+y*y)),Math.asin(clamp(2*(w*y-z*x),-1,1)),Math.atan2(2*(w*z+x*y),1-2*(y*y+z*z))];}
function qstep(q,v,dt){
 const w=v.map(x=>x*D), a=Math.hypot(...w)*dt;
 if(a<1e-9)return q;
 return unit(qmul(q,[Math.cos(a/2),...unit(w).map(x=>x*Math.sin(a/2))]));
}
function slerp(a,b,t){
 let d=dot(a,b);if(d<0){b=b.map(x=>-x);d=-d}
 if(d>.998)return unit(a.map((x,i)=>lerp(x,b[i],t)));
 const u=Math.acos(clamp(d,-1,1));return a.map((x,i)=>(x*Math.sin((1-t)*u)+b[i]*Math.sin(t*u))/Math.sin(u));
}
const tilt=v=>[Math.atan2(v[1],v[2]),Math.atan2(-v[0],Math.hypot(v[1],v[2]))];
const safeIP=s=>{const a=s.trim().split('.');if(a.length!==4||!a.every(x=>/^(0|[1-9]\d{0,2})$/.test(x)&&+x<=255))return null;
 const [x,y]=a.map(Number);return x===10||(x===172&&y>=16&&y<=31)||(x===192&&y===168)?a.join('.'):null;};
let mode='demo', generation=0, controller, lastC=0, seq=null, ticks=null, at=[], q=null, bias=[0,0,0], yawZero=0, calibration=null;
let pose={p:0,r:0,y:0}, target={p:0,r:0,y:0}, motion={}, telemetry=null, runStart=performance.now(), lastDraw=runStart, lastHistory=0, samples=[];
let liveNote='', error='', running=false;
function setStatus(s,msg,good){if($('status').textContent!==s)$('status').textContent=s;$('status').dataset.good=String(good);if($('msg').textContent!==msg)$('msg').textContent=msg;}
function resetLive(){
 generation++;controller?.abort();controller=null;lastC=0;seq=ticks=null;at=[];q=null;bias=[0,0,0];yawZero=0;telemetry=null;calibration=null;error='';liveNote='';running=false;
 target={p:0,r:0,y:0};pose={...target};samples=[];lastHistory=0;
}
function setMode(m){
 resetLive();mode=m;$('demo').setAttribute('aria-pressed',String(m==='demo'));$('live').setAttribute('aria-pressed',String(m==='live'));
 $('connect').hidden=m!=='live';$('patternLabel').hidden=m!=='demo';runStart=performance.now();
 $('pfdTag').textContent=m==='demo'?'SIMULATION':'LIVE IMU / ATT ONLY';
 $('pfdNote').textContent=m==='demo'?'空速、高度、垂直速度為模擬值。':'空速、高度、升降率無感測來源，儀表不填數值。';
 $('dataNote').textContent=m==='demo'?'六軸欄位只顯示 IMU 的實際讀值。':'AX / AY / AZ 為 g；GX / GY / GZ 為 °/s。';
}
function accept(d,now){
 const v=d.values;const rawTick=d.uptime_ms>>>0;
 if(seq===d.seq && ticks!==null && ((rawTick-ticks)>>>0)<0x80000000)return false;
 const elapsed=ticks===null?0:((rawTick-ticks)>>>0);
 if(elapsed>1000){q=null;yawZero=0;bias=[0,0,0];calibration=null;liveNote='資料曾中斷，已重新建立姿態基準。';}
 seq=d.seq;ticks=rawTick;telemetry=v;at.push(now);lastC=now;
 const n=Math.hypot(...v.slice(0,3)),gyro=v.slice(3),still=n>.89&&n<1.11&&Math.hypot(...gyro)<6;
 if(calibration){
  if(!still||v[2]/n<.96)calibration=[];
  else calibration.push(gyro);
  if(calibration.length>=15){
   bias=bias.map((_,i)=>calibration.reduce((s,w)=>s+w[i],0)/calibration.length);q=[1,0,0,0];yawZero=0;calibration=null;liveNote='歸零完成，已重新設定相對偏航與陀螺儀零偏。';
  }
 }
 const [ra,pa]=tilt(v);
 if(!q){
  if(n<.65||n>1.35){liveNote='請先放穩板子，等待建立重力基準。';return true;}
  q=toQ(ra,pa,0);if(liveNote.includes('重力'))liveNote='';
 }else if(elapsed>0&&elapsed<=500){
  const dt=elapsed/1000;
  q=qstep(q,gyro.map((g,i)=>g-bias[i]),dt);
  if(n>.85&&n<1.15&&Math.hypot(...gyro)<90){
   const ye=toE(q)[2];q=slerp(q,toQ(ra,pa,ye),1-Math.exp(-dt/.6));
  }
 }
 const [r,p,y]=toE(q);target={p:-p/D,r:r/D,y:wrap(-y/D-yawZero)};return true;
}
async function poll(ip,g){
 if(g!==generation)return;
 const c=new AbortController();controller=c;
 const timer=setTimeout(()=>c.abort(),1300);
 try{
  const r=await fetch('http://'+ip+'/api/imu',{cache:'no-store',signal:c.signal,redirect:'error'});
  if(!r.ok)throw new Error('板子返回 HTTP '+r.status+'。請核對本機來源與板端允許清單。');
  const d=await r.json();if(g!==generation)return;
  if(!d.ok)throw new Error('板上 API 已通，MPU 感測器尚未讀到（'+String(d.error??'no data').slice(0,50)+'）。');
  if(!Array.isArray(d.values)||d.values.length!==6||!d.values.every(Number.isFinite)||!Number.isInteger(d.uptime_ms)||!Number.isInteger(d.seq))throw new Error('資料格式不是 03 的六軸 API。');
  accept(d,performance.now());error='';
 }catch(e){if(g===generation)error=e.name==='AbortError'?'讀取逾時，請檢查同一區網與板子 IP。':e instanceof TypeError?'連不上／被瀏覽器阻擋，請核對本機網址、板子 IP 和區網權限。':e.message;}
 finally{clearTimeout(timer);if(g===generation){controller=null;setTimeout(()=>poll(ip,g),90);}}
}
$('demo').onclick=()=>setMode('demo');$('live').onclick=()=>setMode('live');$('stop').onclick=()=>resetLive();
$('cal').onclick=()=>{calibration=[];liveNote='';};
$('connect').onsubmit=e=>{
 e.preventDefault();resetLive();const ip=safeIP($('ip').value);
 if(!ip){error='請輸入 ESP32 的區網 IPv4 位址，不要輸入網址。';return;}
 if(location.protocol!=='http:'||!['127.0.0.1','localhost'].includes(location.hostname)||!['','8080'].includes(location.port)){error='接板模式須從 http://127.0.0.1:8080/ 或本機 XAMPP 網址開啟。';return;}
 running=true;poll(ip,generation);
};
$('pattern').onchange=()=>{runStart=performance.now();samples=[];lastHistory=0;$('manual').hidden=$('pattern').value!=='manual';};
const axisNames=['AX','AY','AZ','GX','GY','GZ'];
const axisEls=axisNames.map((name,i)=>{
 const card=document.createElement('div');card.className='tile';const small=document.createElement('small'),b=document.createElement('b');small.textContent=name+(i<3?' · g':' · °/s');card.append(small,b);$('axes').append(card);return b;
});
function sim(t){
 const pat=$('pattern').value;
 if(pat==='manual'){
  const p=+$('p').value,r=+$('r').value,y=+$('y').value;
  ['p','r','y'].forEach((k,i)=>$(k+'O').textContent=[p,r,y][i]+'°');
  return {p,r,y,s:125,a:4200,vs:0};
 }
 if(pat==='bank')return {p:2+2*Math.sin(t*.42),r:33*Math.sin(t*.54),y:wrap(75*(1-Math.cos(t*.54))),s:132+4*Math.sin(t*.37),a:4200+55*Math.sin(t*.32),vs:1056*Math.cos(t*.32)};
 if(pat==='climb')return {p:20*Math.sin(t*.42),r:5*Math.sin(t*.32),y:0,s:128-13*Math.sin(t*.42),a:4400-480*Math.cos(t*.42),vs:12096*Math.sin(t*.42)};
 return {p:6+9*Math.sin(t*.55),r:24*Math.sin(t*.62+.5),y:38*Math.sin(t*.27),s:131+11*Math.sin(t*.45),a:4230+180*Math.sin(t*.22),vs:2376*Math.cos(t*.22)};
}
function ctxOf(id){
 const el=$(id),w=el.clientWidth,h=el.clientHeight,k=Math.min(2,window.devicePixelRatio||1);
 if(!w||!h)return null;
 if(el.width!==Math.round(w*k)||el.height!==Math.round(h*k)){el.width=Math.round(w*k);el.height=Math.round(h*k);}
 const c=el.getContext('2d');c.setTransform(k,0,0,k,0,0);c.clearRect(0,0,w,h);return [c,w,h];
}
function label(c,s,x,y,fill=ink,sz=12,align='left'){c.font=sz+'px ui-monospace,Consolas,monospace';c.textAlign=align;c.textBaseline='middle';c.fillStyle=fill;c.fillText(s,x,y);}
function line(c,a,b,color,width=1){c.beginPath();c.moveTo(...a);c.lineTo(...b);c.strokeStyle=color;c.lineWidth=width;c.stroke();}
function poly(c,p,fill,stroke){c.beginPath();p.forEach(([x,y],i)=>i?c.lineTo(x,y):c.moveTo(x,y));c.closePath();if(fill){c.fillStyle=fill;c.fill();}if(stroke){c.strokeStyle=stroke;c.lineWidth=.65;c.stroke();}}
const mesh=[];
const face=(v,color)=>mesh.push({v,color,n:unit(cross(sub(v[1],v[0]),sub(v[2],v[0])))});
function skin(rings,n,color,cx=0,cy=0){
 for(let i=0;i<rings.length-1;i++)for(let k=0;k<n;k++){
  const point=(j,k0)=>{const [z,r,yScale=1]=rings[j],a=k0*TAU/n;return [cx+r*Math.cos(a),cy+r*yScale*Math.sin(a),z];};
  face([point(i,k),point(i,k+1),point(i+1,k+1),point(i+1,k)],color);
 }
}
skin([[-2.85,.015],[-2.45,.28],[-1.6,.49],[1.67,.46],[2.24,.39],[2.75,.23],[3.13,.028]],16,[219,233,238]);
skin([[1.52,.06],[1.82,.3],[2.12,.34],[2.45,.22],[2.62,.03]],14,[28,51,72],0,.28);
function swept(s,tail){
 const outline=tail?[[.17,.12,-1.95],[1.56,.18,-2.73],[1.48,.18,-2.94],[.17,.12,-2.56]]:[[.36,-.06,.79],[3.42,-.01,-.8],[3.5,-.01,-1.24],[.36,-.08,-.93]];
 const top=outline.map(([x,y,z])=>[s*x,y+.055,z]),bottom=outline.map(([x,y,z])=>[s*x,y-.055,z]);
 const col=tail?[91,165,197]:[145,198,218];
 face(top,col);face([...bottom].reverse(),[68,115,143]);
 for(let i=0;i<4;i++){const j=(i+1)%4;face([top[i],top[j],bottom[j],bottom[i]],col);}
 if(!tail){const t=top.map(v=>[...v]);face([t[1],t[2],[s*2.89,.05,-1.18],[s*2.81,.05,-.48]],[64,219,183]);}
}
[-1,1].forEach(s=>{swept(s,false);swept(s,true);skin([[-1.03,.12],[-.86,.26],[.08,.26],[.3,.18],[.31,.08]],12,[120,163,188],s*1.22,-.36);});
for(const s of [-1,1])face([[s*.035,.15,-1.49],[s*.035,1.52,-2.37],[s*.035,1.48,-2.65],[s*.035,.17,-2.8]],[32,147,166]);
for(let i=0;i<9;i++)for(const s of [-1,1]){
 const z=1.37-i*.294,x=s*.443;
 face([[x,.14,z],[x,.14,z-.117],[x,.025,z-.117],[x,.025,z]],[27,63,86]);
}
function model([x,y,z],a){
 let c=Math.cos(-a.r*D),s=Math.sin(-a.r*D);[x,y]=[x*c-y*s,x*s+y*c];
 c=Math.cos(-a.p*D);s=Math.sin(-a.p*D);[y,z]=[y*c-z*s,y*s+z*c];
 c=Math.cos(a.y*D);s=Math.sin(a.y*D);[x,z]=[x*c+z*s,-x*s+z*c];
 return [x,y,z];
}
function scene(a,active){
 const d=ctxOf('scene');if(!d)return;const [c,w,h]=d;
 const bg=c.createLinearGradient(0,0,0,h);bg.addColorStop(0,'#101f2c');bg.addColorStop(1,'#081119');c.fillStyle=bg;c.fillRect(0,0,w,h);
 const eye={oblique:[5.9,4.1,-7.8],chase:[0,2.5,-10],top:[0,10,-2.5]}[$('view').value];
 const dir=unit(eye.map(x=>-x)),right=unit(cross([0,1,0],dir)),up=unit(cross(dir,right)),f=Math.min(w,h)*1.17;
 const project=p=>{const v=sub(p,eye),z=dot(v,dir);return z>.3?[w/2+dot(v,right)*f/z,h*.49-dot(v,up)*f/z,z]:null;};
 for(let i=-12;i<=12;i++){
  for(const [a0,b] of [[[i,-1.65,-12],[i,-1.65,12]],[[-12,-1.65,i],[12,-1.65,i]]]){
   const x=project(a0),y=project(b);if(x&&y)line(c,x.slice(0,2),y.slice(0,2),i===0?'#42677b':'#203746');
  }
 }
 const light=unit([-2,6,-2]), projected=[];
 for(const m of mesh){
  const v=m.v.map(p=>model(p,a)),points=v.map(project);if(points.some(z=>!z))continue;
  const n=unit(model(m.n,a));
  const intensity=.56+.44*Math.abs(dot(n,light));const rgb=m.color.map(x=>Math.round(x*intensity));
  projected.push({z:points.reduce((sum,p)=>sum+p[2],0)/points.length,points,p:'rgb('+rgb.join(',')+')'});
 }
 projected.sort((a,b)=>b.z-a.z).forEach(m=>poly(c,m.points,m.p,m.p));
 const h0=project([0,-1.65,0]);if(h0){label(c,'⊕',h0[0],h0[1],rgba[0],16,'center');}
 label(c,active?'ATTITUDE MODEL':'NO LIVE DATA',15,18,active?rgba[0]:rgba[2],10);
 label(c,'X / AIRFRAME REFERENCE',15,h-15,'#86a5b4',10);
}
function pfd(a,active,m){
 const d=ctxOf('pfd');if(!d)return;const [c,w,h]=d;
 const x=w/2,y=h*.48,r=Math.min(h*.365,w*.255),step=r/37;
 c.fillStyle='#09151d';c.fillRect(0,0,w,h);
 if(active){
  c.save();c.beginPath();c.arc(x,y,r,0,TAU);c.clip();
  c.translate(x,y);c.rotate(-a.r*D);
  const off=clamp(a.p,-60,60)*step;
  const sky=c.createLinearGradient(0,-r*2,0,off);sky.addColorStop(0,'#164d88');sky.addColorStop(1,'#4ba8d7');
  const soil=c.createLinearGradient(0,off,0,off+r*1.65);soil.addColorStop(0,'#a97653');soil.addColorStop(1,'#543627');
  c.fillStyle=sky;c.fillRect(-r*3,-r*3,r*6,off+r*3);c.fillStyle=soil;c.fillRect(-r*3,off,r*6,r*4);
  line(c,[-3*r,off],[3*r,off],'#f9f4e6',2);
  for(let v=-60;v<=60;v+=5){
   if(!v)continue;const z=off-v*step,len=v%10===0?r*.24:r*.12;
   line(c,[-len,z],[len,z],'#f0f6fb',v%10===0?1.45:1);
   if(v%10===0){label(c,String(Math.abs(v)),-len-9,z,ink,9,'right');label(c,String(Math.abs(v)),len+9,z,ink,9);}
  }
  c.restore();
 }else{c.fillStyle='#122733';c.beginPath();c.arc(x,y,r,0,TAU);c.fill();label(c,'ATTITUDE NOT AVAILABLE',x,y+30,rgba[2],10,'center');}
 c.beginPath();c.arc(x,y,r+1,0,TAU);c.strokeStyle='#688d9e';c.lineWidth=1.2;c.stroke();
 const ap=(a0,r0)=>[x+r0*Math.sin(a0*D),y-r0*Math.cos(a0*D)];
 for(const i of [-60,-45,-30,-20,-10,0,10,20,30,45,60])line(c,ap(i,r+3),ap(i,r+(i%30===0?12:8)),ink,1);
 if(active){const a0=clamp(a.r,-75,75);poly(c,[ap(a0,r+2),ap(a0-3,r+14),ap(a0+3,r+14)],rgba[2]);}
 poly(c,[[x-r*.56,y-3],[x-r*.22,y-3],[x-r*.16,y+6],[x-r*.22,y+6],[x-r*.27,y+1],[x-r*.56,y+1]],rgba[2],'#442b16');
 poly(c,[[x+r*.56,y-3],[x+r*.22,y-3],[x+r*.16,y+6],[x+r*.22,y+6],[x+r*.27,y+1],[x+r*.56,y+1]],rgba[2],'#442b16');
 c.strokeStyle=rgba[2];c.lineWidth=1.7;c.strokeRect(x-3,y-3,6,6);
 function tape(cx,value,inc,tag,unitName){
  const tw=clamp(w*.16,45,88),th=r*1.46,t0=y-th/2;
  c.fillStyle='#112735';c.fillRect(cx-tw/2,t0,tw,th);c.strokeStyle='#355567';c.lineWidth=1;c.strokeRect(cx-tw/2,t0,tw,th);
  label(c,tag,cx,t0-13,dim,10,'center');label(c,unitName,cx,t0+th+12,dim,9,'center');
  c.save();c.beginPath();c.rect(cx-tw/2,t0,tw,th);c.clip();
  if(Number.isFinite(value)){
   const base=Math.floor(value/inc)*inc;
   for(let i=-3;i<=3;i++){const v=base+i*inc,yy=y+(value-v)/inc*(th/5.3);line(c,[cx+tw/2-10,yy],[cx+tw/2-3,yy],dim);label(c,String(v),cx+tw/2-14,yy,dim,9,'right');}
  }
  c.restore();
  c.fillStyle='#080e13';c.fillRect(cx-tw/2-2,y-13,tw+4,26);c.strokeStyle=rgba[0];c.strokeRect(cx-tw/2-2,y-13,tw+4,26);
  label(c,Number.isFinite(value)?String(Math.round(value)):'—',cx,y,rgba[0],15,'center');
 }
 tape(w*.115,m.s,10,'SPD','kt');tape(w*.885,m.a,200,'ALT','ft');
 const band=Math.min(w*.64,345),x0=w/2-band/2,vY=h-33;
 c.fillStyle='#102631';c.fillRect(x0,vY-9,band,29);c.strokeStyle='#355567';c.strokeRect(x0,vY-9,band,29);
 c.save();c.beginPath();c.rect(x0,vY-9,band,29);c.clip();
 if(active){
  for(let i=-6;i<=6;i++){const v=Math.round(a.y/10)*10+10*i,xx=x+(v-a.y)*band/105;
   line(c,[xx,vY-8],[xx,vY-3],dim);label(c,String(wrap(v)),xx,vY+7,ink,10,'center');
  }
 }else label(c,'—',x,vY+6,dim,12,'center');
 c.restore();poly(c,[[x,vY-7],[x-4,vY-15],[x+4,vY-15]],rgba[2]);
 label(c,'REL YAW',x0-5,vY+4,dim,9,'right');
}
function trend(now){
 const s=ctxOf('trend');if(!s)return;const [c,w,h]=s,x0=39,x1=w-12,y0=12,y1=h-21,L=Math.max(45,Math.ceil(samples.reduce((l,x)=>Math.max(l,Math.abs(x.p??0),Math.abs(x.r??0),Math.abs(x.y??0)),0)/45)*45);
 for(const j of [-1,-.5,0,.5,1]){const py=y0+(1-j)*(y1-y0)/2;line(c,[x0,py],[x1,py],'#334a57');if(j%1===0)label(c,Math.round(j*L)+'°',x0-5,py,dim,9,'right');}
 for(let i=0;i<=5;i++){const px=lerp(x0,x1,i/5);line(c,[px,y0],[px,y1],'#253942');if(i===0||i===5)label(c,i===0?'−10 s':'0 s',px,h-8,dim,9,i===0?'left':'right');}
 c.save();c.beginPath();c.rect(x0,y0,x1-x0,y1-y0);c.clip();
 ['p','r','y'].forEach((k,i)=>{c.beginPath();let last=null;
  for(const s0 of samples){
   if(s0[k]===null){last=null;continue;}
   const px=lerp(x0,x1,1-(now-s0.t)/10000),py=y0+(1-s0[k]/L)*(y1-y0)/2;
   if(last===null||Math.abs(last-s0[k])>180)c.moveTo(px,py);else c.lineTo(px,py);
   last=s0[k];
  }
  c.strokeStyle=rgba[i];c.lineWidth=1.65;c.stroke();
 });c.restore();
}
function angle(x){return (Math.abs(x)<.05?'':x>0?'+':'')+(Math.abs(x)<.05?'0.0':x.toFixed(1))+'°';}
function draw(now){
 const dt=clamp((now-lastDraw)/1000,0,.1);lastDraw=now;
 if(mode==='demo'){
  motion=sim((now-runStart)/1000);target={p:motion.p,r:motion.r,y:motion.y};setStatus('SIM / 正在模擬','未接感測器：可選預設動作或切換到手動姿態。',true);
 }else motion={};
 while(at.length&&at[0]<now-2000)at.shift();
 const fresh=mode==='live'&&lastC!==0&&now-lastC<1050;
 const active=mode==='demo'||fresh&&!!q;
 if(mode==='live'){
  $('cal').disabled=!fresh;
  if(!fresh&&calibration){calibration=null;liveNote='';}
  if(error)setStatus(fresh?'IMU / 接收異常':'IMU / 未收到新資料',error,false);
  else if(fresh)setStatus(active?'IMU / 即時讀取':'IMU / 等待基準',calibration?'請將 +Z 朝上平放並保持不動，正在取 '+calibration.length+' / 15 筆。':liveNote||'區網監看：偏航以連線時為基準，可能慢慢漂移。',active);
  else setStatus(running?'IMU / 等待資料':'IMU / 待連線',running?'ESP32 資料尚未收到，或已停止更新。':'填入序列監控視窗顯示的 ESP32 IP。',false);
 }
 if(active){
  const k=1-Math.exp(-dt/.13);
  pose.p=lerp(pose.p,target.p,k);pose.r=wrap(pose.r+wrap(target.r-pose.r)*k);pose.y=wrap(pose.y+wrap(target.y-pose.y)*k);
 }
 if(now-lastHistory>=90){
  lastHistory=now;samples.push(active?{...pose,t:now}:{p:null,r:null,y:null,t:now});
  while(samples.length&&samples[0].t<now-10100)samples.shift();
 }
 for(const [id,k] of [['pitch','p'],['roll','r'],['yaw','y']])$(id).textContent=active?angle(pose[k]):'—';
 $('speed').textContent=mode==='demo'?Math.round(motion.s)+' kt':'—';$('alt').textContent=mode==='demo'?Math.round(motion.a)+' ft':'—';$('vs').textContent=mode==='demo'?Math.round(motion.vs)+' fpm':'—';
 $('rate').textContent=mode==='demo'?'SIM / 無原始量測':fresh?(at.length/2).toFixed(1)+' 筆／秒':'IMU / —';
 axisEls.forEach((el,i)=>el.textContent=fresh&&telemetry?telemetry[i].toFixed(i<3?3:1):'—');
 scene(active?pose:{p:0,r:0,y:0},active);pfd(pose,active,motion);trend(now);requestAnimationFrame(draw);
}
setMode('demo');requestAnimationFrame(draw);
