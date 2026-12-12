// Oracle hors produit v5, indépendant du générateur Python (CRC bit à bit,
// COBS par curseur). Ne constitue pas le codec DEV-03, ni une preuve de session.
import fs from 'node:fs';
import assert from 'node:assert/strict';
const fixture=JSON.parse(fs.readFileSync('tests/fixtures/contracts/v5.json','utf8'));
const bytes=hex=>{assert.match(hex,/^(?:[0-9a-f]{2})+$/);return Buffer.from(hex,'hex')};
function decode(frame){
  assert.equal(frame.at(-1),0);assert(frame.length<=130);
  let out=[];
  for(let i=0;i<frame.length-1;){
    const code=frame[i++];assert(code>0 && i+code-1<=frame.length-1);
    for(let n=1;n<code;n++){const x=frame[i++];assert(x!==0);out.push(x)}
    if(code<255 && i<frame.length-1)out.push(0);
  }
  return Buffer.from(out);
}
function crc(b){let c=65535;for(const x of b){c^=x<<8;for(let i=0;i<8;i++)c=((c<<1)^((c&32768)?0x1021:0))&65535}return c}
assert.equal(crc(Buffer.from('123456789')),0x29b1);
export function validStatus(s){
  const {transaction,request,step,phase,reason,progress,faces,flags,revision}=s;
  if(!transaction||!request||step>10||flags>2||progress>100||faces!==((1<<Math.min(Math.max(step-2,0),6))-1))return false;
  if([1,2].includes(phase))return step>=2&&step<=9&&reason===0&&(phase===2||progress===0);
  if(phase===3)return step>=2&&step<=9&&progress===0&&([1,3,4].includes(reason)||(reason===2&&step<=7));
  if([4,5,6].includes(phase))return step===10&&reason===0&&progress===100&&(phase!==6||flags===1);
  if(phase===7)return step>=1&&progress===0&&[0,5,6,9].includes(reason);
  if(phase===8){
    if(progress!==0)return false;
    if(step===0)return flags===0&&revision===0&&[3,5,8,10].includes(reason);
    return [3,4,5,6,8,9,10].includes(reason)||(reason===7&&step===10);
  }
  return phase===9&&step===0&&reason===0&&progress===0;
}
function readStatus(b,o){return {transaction:b.readUInt32LE(o),request:b.readUInt16LE(o+4),step:b[o+6],phase:b[o+7],reason:b[o+8],progress:b[o+9],faces:b[o+10],flags:b[o+11],revision:b.readUInt32LE(o+12)}}
// Domaines structurels hors produit ; aucune preuve de qualification matérielle.
function validParameter(id,value){
  const domain={1:[0,100,5],2:[0,2,1],3:[0,20,5],4:[0,100,10],
    5:[0,100,5],6:[0,100,5],7:[0,100,5],8:[0,100,5],9:[0,100,5],
    10:[180,900,30],11:[0,1,1],12:[0,150,5],13:[0,70,5],14:[0,100,5]}[id];
  return Boolean(domain&&value>=domain[0]&&value<=domain[1]&&(value-domain[0])%domain[2]===0);
}
function verify(x){try{
  const radio=x.link==='radio', b=radio?bytes(x.decoded_hex):decode(bytes(x.framed_hex));
  if(b.toString('hex')!==x.decoded_hex||b.length!==x.length||b.length>128)return false;
  const header=radio?32:26, off=header-2, type=b[3];
  if(b.length<header+2||b.readUInt16LE(0)!==(radio?0x5243:0x4442)||b[2]!==5||b.length!==header+b.readUInt16LE(off)+2||b.readUInt16LE(b.length-2)!==crc(b.subarray(0,-2)))return false;
  const lens=radio?{1:0,2:0,3:0,16:8,17:34,32:8,33:16}:{1:0,2:97,3:40,4:13};
  if(b.readUInt16LE(off)!==lens[type])return false;
  const direction=radio?([2,17,33].includes(type)?'V>S':'S>V'):([1,4].includes(type)?'C>S':'S>C');
  if(direction!==x.direction)return false;
  const a=b.readBigUInt64LE(4),epoch=b.readBigUInt64LE(12),seq=b.readUInt32LE(20);
  if(radio){
    const hf=b[28],ack=b.readUInt32LE(24);
    if(!a||hf&~1||b[29]||(!(hf&1)&&ack))return false;
    if(type===1){if(epoch||seq||hf)return false}else if(!epoch)return false;
    if(type===2&&(seq||hf))return false;
    if(type===3&&(seq!==1||hf))return false;
    if([32,33].includes(type)&&(hf||ack))return false;
    if(type===32){
      const tx=b.readUInt32LE(32),req=b.readUInt16LE(36),action=b[38],step=b[39];
      return Boolean(tx&&req&&((action===1&&req===1&&step===1)||(action===2&&step>=2&&step<=9)||(action===3&&step===10)||([4,5,6].includes(action)&&step===0)));
    }
    if(type===33)return validStatus(readStatus(b,32));
    if(type===16){
      const steering=b.readInt16LE(32),accel=b.readUInt16LE(34),brake=b.readUInt16LE(36),flags=b.readUInt16LE(38);
      if(Math.abs(steering)>1000||accel>200||brake>1000||flags&~30)return false;
      if(!(flags&12)&&(flags&2)&&((flags&16)||steering||accel||brake))return false;
    }
    if(type===17){
      const v=b.readUInt16LE(56);
      if(b[50]>3||b.readUInt32LE(51)&~0x1fffb||v&~127||b[61])return false;
      if(!(v&1)&&b.subarray(32,44).some(Boolean))return false;
      for(const [bit,at] of [[1,44],[2,46],[3,48],[5,58]])if(Boolean(v&(1<<bit))===(b.readUInt16LE(at)===65535))return false;
      if(Boolean(v&16)===(b.readInt8(55)===-128)||b.readInt8(55)>0)return false;
      if(v&64?b[60]>20:b[60]!==0)return false;
    }
  }else{
    if(type===1)return a===0n&&epoch!==0n&&seq===0;
    if(!a||!epoch)return false;
    if(type===4)return b[34]<=3;
    if(type===3){
      const v=b.readUInt16LE(30);
      if(v&~63||b.readUInt16LE(64)||b.readUInt32LE(32)&~0x1ffff)return false;
      for(const [bit,start,end] of [[0,32,36],[1,36,48],[2,48,52],[3,52,56],[4,56,60],[5,60,64]])if(!(v&(1<<bit))&&b.subarray(start,end).some(Boolean))return false;
    }
    if(type===2){
      const flags=b.readUInt16LE(59),v=b.readUInt32LE(55),mode=b[105],q=b[106],step=b[100],total=b[101];
      if(b.readUInt32LE(28)&~0x1fffb||b.readUInt32LE(32)&~0x1fffb||b[36]===2||b[36]>22||flags&~0x1f7f||v&~0xfff)return false;
      if(b[26]>4||![0,1,2,3,255].includes(b[27])||b[39]>4||b[40]>9)return false;
      const page=b[37],sel=b[38];
      if(page<1||page>5||sel!==255&&sel>(page===2?5:4))return false;
      const edit=b.readUInt16LE(41),candidate=b.readInt32LE(43);
      if(b[39]===1?!validParameter(edit,candidate):edit!==0||candidate!==0)return false;
      if(!validParameter(10,b.readUInt16LE(70))||!validParameter(12,b.readUInt16LE(72)))return false;
      for(const [at,max,grid] of [[61,100,5],[63,20,5],[64,100,10],[65,100,5],[66,100,5],[67,100,5],[68,100,5],[69,100,5],[102,70,5],[103,100,5]])if(b[at]>max||b[at]%grid)return false;
      if(![0,1,2,255].includes(b[62])||b[104]>1||mode>1||q&~15||Math.abs(b.readInt16LE(74))>150||Math.abs(b.readInt16LE(76))>1000||b.readUInt16LE(78)>1000||b.readUInt16LE(80)>1000||b[99]>20)return false;
      if(mode===1&&(!(q&8)||(q&7)||(flags&24)||b.readInt16LE(74)!==0))return false;
      if(!(flags&8)&&b.readInt16LE(74)!==0)return false;
      if(!(v&1)&&(b[27]!==255||b.readUInt32LE(32)!==0))return false;
      for(const [bit,start,end] of [[1,76,82],[2,74,76],[4,84,88]])if(!(v&(1<<bit))&&b.subarray(start,end).some(Boolean))return false;
      for(const [bit,at] of [[3,82],[6,89],[7,91],[8,93],[9,95],[10,97]])if(Boolean(v&(1<<bit))===(b.readUInt16LE(at)===65535))return false;
      if(Boolean(v&32)===(b.readInt8(88)===-128)||b.readInt8(88)>0||(!(v&2048)&&b[99]))return false;
      const extension=b.subarray(107,123),phase=b[117],cal=page===5&&b[40]===5;
      if(!cal&&extension.some(Boolean))return false;
      if(cal){
        if(b.readUInt16LE(41)||b.readInt32LE(43)||flags&(4096|1024|8|16)||b.readInt16LE(74))return false;
        if(!((step===0&&total===0)||(step>=1&&step<=10&&total===10)))return false;
        if(!phase){if(extension.some(Boolean))return false}else{
          const s={transaction:b.readUInt32LE(107),revision:b.readUInt32LE(111),request:b.readUInt16LE(115),step,phase,reason:b[118],progress:b[119],faces:b[120],flags:b[122]};
          if(!validStatus(s)||b[121]!== (b[122]&1))return false;
        }
      }else if([2,3].includes(b[40])){if(step<1||step>5||total!==5)return false}else if(step||total)return false;
    }
  }
  return true;
}catch{return false}}
let positive=0,negative=0;
const failures=[];
for(const x of fixture.cases){
  if(verify(x)!==x.expected_codec_accept)failures.push(x.name+' : '+x.rule);
  if(x.expected_codec_accept)positive++;else negative++;
}
assert.deepEqual(failures,[],'verdicts de référence divergents');
assert.equal(new Set(fixture.cases.map(x=>x.name)).size,fixture.cases.length);
for(const [name,n] of [['req_1_1',42],['status_1_2_0_0',50],['snapshot_absent',125]])assert.equal(fixture.cases.find(x=>x.name===name).length,n);
// CRC/COBS vérifiés même sur toutes les mutations sémantiques : pas de faux négatif CRC.
for(const x of fixture.cases.filter(x=>!['CRC','taille exacte','COBS/bornes','payload_len'].includes(x.rule))){
  const b=bytes(x.decoded_hex);assert.equal(b.readUInt16LE(b.length-2),crc(b.subarray(0,-2)),x.name);
  if(x.link==='uart')assert.equal(decode(bytes(x.framed_hex)).toString('hex'),x.decoded_hex,x.name);
}
console.log(JSON.stringify({status:'reference_only_not_DEV03_codec',pass:positive+negative,positive,negative,hardware:false}));
