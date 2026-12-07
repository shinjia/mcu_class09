'use strict';
(function(root){
  function decodeImuFrame(view){
    if(!(view instanceof DataView) || view.byteLength<6 || view.getUint8(0)!==1) return null;
    const flags=view.getUint8(1),seq=view.getUint32(2,true);
    if(flags===0 && view.byteLength===6) return {seq,values:null};
    if(flags!==1 || view.byteLength!==18) return null;
    return {seq,values:Array.from({length:6},(_,i)=>view.getInt16(6+i*2,true)/(i<3?16384:131))};
  }
  if(typeof module==='object'&&module.exports)module.exports={decodeImuFrame};
  root.decodeImuFrame=decodeImuFrame;
})(globalThis);
