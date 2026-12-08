const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm');
const {decodeImuFrame}=require('../web/frame.js');
const sample=new DataView(Uint8Array.from([1,1,0x78,0x56,0x34,0x12,0,0,0,0,0,0x40,0x83,0,0x7d,0xff,0,0x80]).buffer);
const missing=new DataView(Uint8Array.from([1,0,7,0,0,0]).buffer);
const decoded=decodeImuFrame(sample);
assert.equal(decoded.seq,0x12345678);assert.deepEqual(decoded.values,[0,0,1,1,-1,-32768/131]);
assert.equal(decodeImuFrame(missing).values,null);
assert.equal(decodeImuFrame(new DataView(sample.buffer,0,6)),null);
class Events {
 constructor(){this.cb={};}
 addEventListener(k,v){this.cb[k]=v;}
 removeEventListener(k,v){if(this.cb[k]===v)delete this.cb[k];}
 emit(k,target=this){this.cb[k]?.({target});}
}
const ch=new Events();ch.startNotifications=async function(){this.started=true;};
const device=new Events();
device.name='MPU6500-A1B2C3';
device.gatt={connected:false,async connect(){this.connected=true;return this;},disconnect(){this.connected=false;},async getPrimaryService(id){assert.match(id,/^6f650001/);return {getCharacteristic:async id=>{assert.match(id,/^6f650002/);return ch;}}}};
const fake=()=>({children:[],style:{},append(x){this.children.push(x);},getBoundingClientRect(){return {width:0,height:0};}});
const ids={},get=id=>ids[id]??=fake();
let now=1000,timer;
const scope={
 decodeImuFrame,document:{getElementById:get,createElement:fake},
 performance:{now:()=>now},window:{isSecureContext:true},
 navigator:{bluetooth:{requestDevice:async opt=>{assert.match(opt.filters[0].services[0],/^6f650001/);return device;}}},
 setInterval(fn){timer=fn;},Date
};
vm.runInNewContext(fs.readFileSync(new URL('../web/app.js','file://'+__filename),'utf8'),scope);
(async()=>{
 await get('connect').onclick();assert.equal(ch.started,true);
 ch.value=sample;ch.emit('characteristicvaluechanged');
 assert.equal(get('acc').children[2].children[0].textContent,'1.000');
 ch.value=missing;ch.emit('characteristicvaluechanged');
 assert.equal(get('acc').children[2].children[0].textContent,'—');
 assert.match(get('status').textContent,/沒有有效讀值/);
 ch.value=sample;ch.emit('characteristicvaluechanged');now+=2000;timer();
 assert.match(get('status').textContent,/超時/);
 get('disconnect').onclick();
 assert.equal(device.gatt.connected,false);
 assert.equal(get('disconnect').disabled,true);
 console.log('Packet decode, connection, Notify, invalid data, stale and disconnect passed');
})().catch(e=>{console.error(e);process.exitCode=1;});
