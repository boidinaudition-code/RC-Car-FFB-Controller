// Independent structural check of v4 golden vectors, NOT the production codec.
import fs from 'node:fs';
import assert from 'node:assert/strict';
const fixture=JSON.parse(fs.readFileSync('tests/fixtures/contracts/v4.json','utf8'));
const bytes=hex=>{if(typeof hex!=='string'||!/^([0-9a-f]{2})+$/.test(hex))throw Error('hex');return Buffer.from(hex,'hex')};
function decode(frame){if(frame.at(-1)!==0||frame.length>130)throw Error('delimiter/size');let out=[];for(let i=0;i<frame.length-1;){let n=frame[i++];if(n===0||i+n-1>frame.length-1)throw Error('COBS');for(let j=0;j<n-1;j++){let v=frame[i++];if(v===0)throw Error('embedded delimiter');out.push(v)}if(n<255&&i<frame.length-1)out.push(0)}return Buffer.from(out)}
function crc(b){let c=65535;for(let x of b){c^=x<<8;for(let j=0;j<8;j++)c=((c<<1)^((c&32768)?0x1021:0))&65535}return c}
assert.equal(crc(Buffer.from('123456789','ascii')),0x29b1);
function verify(x){
 try{
  let b=x.link==='uart'?decode(bytes(x.framed_hex)):bytes(x.decoded_hex);
  if(x.decoded_hex&&b.toString('hex')!==x.decoded_hex)return false;
  const radio=x.link==='radio',off=radio?30:24;
  if(b.length>128||b.length<off+4||b.length!==x.length||b[2]!==4||b.readUInt16LE(0)!==(radio?0x5243:0x4442))return false;
  const n=b.readUInt16LE(off),type=b[3];
  if(b.length!==off+4+n||b.readUInt16LE(b.length-2)!==crc(b.subarray(0,-2)))return false;
  const lens=radio?{1:0,2:0,3:0,16:8,17:34}:{1:0,2:81,3:40,4:13};
  if(n!==lens[type])return false;
  if(radio){
   if(b[28]&~1||b[29]!==0||(!(b[28]&1)&&b.readUInt32LE(24)!==0))return false;
   if(b.readBigUInt64LE(4)===0n)return false;
   if(type===1){if(b.readBigUInt64LE(12)!==0n||b.readUInt32LE(20)!==0||b[28])return false;}else if(b.readBigUInt64LE(12)===0n)return false;
   if(type===2&&(b.readUInt32LE(20)!==0||b[28]))return false;
   if(type===3&&(b.readUInt32LE(20)!==1||b[28]))return false;
   if(type===16){const steer=b.readInt16LE(32),accel=b.readUInt16LE(34),brake=b.readUInt16LE(36),flags=b.readUInt16LE(38);
    if(steer < -1000||steer>1000||accel>200||brake>1000||flags&~30)return false;
    // STOP/DISARM dominate even with other flag combinations.
    if(!(flags&12)&&((flags&2)&&(flags&16||steer!==0||accel!==0||brake!==0)))return false;
   }
   if(type===17){const v=b.readUInt16LE(56);if((b.readUInt32LE(51)&~0x1fffb)!==0||b[50]>4||v&~127||b[61]!==0)return false;
    if(!(v&1)&&b.subarray(32,44).some(Boolean))return false;
    for(const [bit,at] of [[1,44],[2,46],[3,48],[5,58]])if(Boolean(v&(1<<bit))===(b.readUInt16LE(at)===65535))return false;
    if(Boolean(v&16)===(b.readInt8(55)===-128))return false;
    if(v&64?b[60]>20:b[60]!==0)return false;
   }
  }else if(type===1){if(b.readBigUInt64LE(4)!==0n||b.readBigUInt64LE(12)===0n||b.readUInt32LE(20)!==0)return false;
  }else if(type===3){if(b.readUInt16LE(64)!==0||b.readUInt16LE(30)&~63||b.readUInt32LE(32)&~0x1ffff)return false;
  }else if(type===4){if(b[34]>3)return false;
  }else if(type===2){
   const flags=b.readUInt16LE(59),mode=b[105],q=b[106],page=b[37],sel=b[38],expo=b[102],prog=b[103],pref=b[104];
   if((b.readUInt32LE(28)&~0x1fffb)!==0||(b.readUInt32LE(32)&~0x1fffb)!==0||b[36]===2||b[36]>22||flags&~0x1f7f)return false;
   if(b[26]>4||![0,1,2,3,4,255].includes(b[27])||b[39]>4||b[40]>9||b.readUInt32LE(55)&~0xfff||b[61]>100||b[61]%5||![0,1,2,255].includes(b[62])||b[63]>20||b[63]%5||b[64]>100||b[64]%10||b.subarray(65,70).some(v=>v>100||v%5)||b.readUInt16LE(70)>900||b.readUInt16LE(72)>150||Math.abs(b.readInt16LE(74))>150||Math.abs(b.readInt16LE(76))>1000||b.readUInt16LE(78)>1000||b.readUInt16LE(80)>1000||b[99]>20)return false;
   if(page<1||page>5||sel!==255&&sel>(page===2?5:4)||expo>70||expo%5||prog>100||prog%5||pref>1||mode>1||q&~15)return false;
   if(mode===1&&(!(q&8)||(q&7)||(flags&24)||b.readInt16LE(74)!==0))return false;
  }
  if(!radio&&type!==1&&(b.readBigUInt64LE(4)===0n||b.readBigUInt64LE(12)===0n))return false;
  return true;
 }catch{return false}
}
let pass=0,negative=0,positive=0;
for(let x of fixture.cases){assert.equal(verify(x),x.expected_codec_accept,x.name);pass++;if(x.expected_codec_accept)positive++;else negative++;}
assert.equal(pass,41);assert.equal(positive,17);assert.equal(negative,24);
// Mutate valid vectors and recompute CRC/COBS so rejects test semantics, not CRC.
function cobs(b){let out=[0],at=0,n=1;for(const x of b){if(x===0){out[at]=n;at=out.length;out.push(0);n=1;}else{out.push(x);n++;if(n===255){out[at]=n;at=out.length;out.push(0);n=1;}}}out[at]=n;return Buffer.from([...out,0]);}
function reject(name,offset,value){let src=fixture.cases.find(x=>x.name===name),b=bytes(src.decoded_hex);b[offset]=value;b.writeUInt16LE(crc(b.subarray(0,-2)),b.length-2);let x={...src,decoded_hex:b.toString('hex')};if(src.link==='uart')x.framed_hex=cobs(b).toString('hex');assert.equal(verify(x),false,name+' offset '+offset);}
const mutations=[['hello',20,1],['hello',24,1],['telemetry_disarmed',61,1],['telemetry_disarmed',57,1],['telemetry_disarmed',50,9],['telemetry_disarmed',60,21],['ui_status',34,4],['ui_diag',64,1],['ui_diag',31,1],['ui_snapshot',39,9],['ui_snapshot',61,101],['ui_snapshot',62,3],['ui_snapshot',64,85],['ui_snapshot',65,101],['ui_snapshot',56,255],['ui_snapshot',99,21]];
for(const m of mutations)reject(...m);
console.log(JSON.stringify({status:'structural_reference_only',pass,positive,negative,semantic_negative_mutations:mutations.length},null,2));
