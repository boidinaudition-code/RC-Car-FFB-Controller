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
   if(b[28]&~1||b[29]!==0)return false;
   if(type===16){const steer=b.readInt16LE(32),accel=b.readUInt16LE(34),brake=b.readUInt16LE(36),flags=b.readUInt16LE(38);
    if(steer < -1000||steer>1000||accel>200||brake>1000||flags&~30)return false;
    // STOP/DISARM dominate even with other flag combinations.
    if(!(flags&12)&&((flags&2)&&(flags&16||steer!==0||accel!==0||brake!==0)))return false;
   }
   if(type===17&&((b.readUInt32LE(51)&~0x1fffb)!==0))return false;
  }else if(type===2){
   const flags=b.readUInt16LE(59),mode=b[105],q=b[106],page=b[37],sel=b[38],expo=b[102],prog=b[103],pref=b[104];
   if((b.readUInt32LE(28)&~0x1fffb)!==0||(b.readUInt32LE(32)&~0x1fffb)!==0||b[36]===2||b[36]>22||flags&~0x1f7f)return false;
   if(page<1||page>5||sel!==255&&sel>(page===2?5:4)||expo>70||expo%5||prog>100||prog%5||pref>1||mode>1||q&~15)return false;
   if(mode===1&&(!(q&8)||(q&7)||(flags&24)||b.readInt16LE(74)!==0))return false;
  }
  return true;
 }catch{return false}
}
let pass=0,negative=0,positive=0;
for(let x of fixture.cases){assert.equal(verify(x),x.expected_codec_accept,x.name);pass++;if(x.expected_codec_accept)positive++;else negative++;}
assert.equal(pass,41);assert.equal(positive,17);assert.equal(negative,24);
console.log(JSON.stringify({status:'structural_reference_only',pass,positive,negative},null,2));
