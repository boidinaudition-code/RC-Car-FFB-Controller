// Abstract v4 session integration. Deliberately separate from production codec/radio.
import assert from 'node:assert/strict';
import {evaluate} from './v4_policy_reference.mjs';
const elapsed=(now,then)=>(now-then)>>>0;
const newer=(a,b)=>{let d=elapsed(a,b);return d>0&&d<=0x7fffffff;};
class Link {
 constructor(tuple){this.active=true;this.tuple=tuple;this.seq=0;this.ack=0;this.rx=0;this.progress=0;this.history=new Map();}
 tx(seq,t){this.history.set(seq,t);if(this.history.size>64)this.history.delete(this.history.keys().next().value);}
 accept(p,t,max,allowStop=false){
  if(!this.active)return false;
  if(this.expired(t,max,!allowStop)){this.active=false;return false;}
  if(p.version!==4||p.tuple!==this.tuple||!p.valid||!newer(p.seq,this.seq))return false;
  const exceptional=allowStop&&(p.stop||p.disarm);
  const known=this.history.has(p.ack)&&elapsed(t,this.history.get(p.ack))<max&&(p.ack===this.ack||newer(p.ack,this.ack));
  if(!exceptional&&!known)return false;
  this.seq=p.seq;if(known){if(p.ack!==this.ack)this.progress=t;this.ack=p.ack;}this.rx=t;if(exceptional)this.active=false;return true;
 }
 expired(t,max,progress=false){return elapsed(t,this.rx)>=max||progress&&elapsed(t,this.progress)>=max;}
}
let checks=0;const eq=(a,b,label)=>{assert.equal(a,b,label);checks++;};
function frame(seq,ack,extra={}){return {version:4,tuple:'new',valid:true,seq,ack,...extra};}
function nominal(){let s=new Link('new'),v=new Link('new');s.tx(1,0);v.tx(1,0);eq(v.accept(frame(2,1),20,120,true),true,'fresh command');eq(s.accept(frame(1,1),20,150),true,'fresh telemetry');return {s,v};}
{
 const {s,v}=nominal();for(const extra of [{version:3},{tuple:'old'},{valid:false}])eq(v.accept(frame(3,1,extra),30,120,true),false,'invalid command');
 eq(v.rx,20,'no timer refresh');eq(v.accept(frame(2,1),30,120,true),false,'duplicate');
 eq(v.accept(frame(3,99),30,120,true),false,'unknown ack');eq(v.accept(frame(3,1),120,120,true),false,'ACK deadline inclusive');eq(v.expired(139,120),false,'before command timeout');eq(v.expired(140,120),true,'command timeout inclusive');v.tx(2,130);eq(v.accept(frame(3,2),140,120,true),false,'fresh data cannot defeat expired deadline');eq(v.active,false,'session invalidated');
 eq(s.accept(frame(2,1),100,150),true,'repeat ACK fresh');eq(s.progress,20,'no ACK progress refresh');eq(s.expired(170,150,true),true,'ACK progress deadline');
}
{
 const {v}=nominal();eq(v.accept(frame(3,0,{stop:true}),120,120,true),true,'STOP with missing ACK');eq(v.accept(frame(4,0,{stop:true,tuple:'old'}),121,120,true),false,'old session STOP rejected');eq(v.accept(frame(4,1),121,120,true),false,'no RUN after STOP in old session');
}
{
 const v=new Link('new');v.seq=0xffffffff;v.ack=0xffffffff;v.tx(0,0);eq(v.accept(frame(0,0),1,120,true),true,'wrap');eq(newer(0x80000000,0),false,'half-range not newer');eq(elapsed(4,0xfffffffe),6,'clock wrap');
}
const init={state:'DISARMED',mode:'NORMAL',healthy:true,vehicle_disarmed:true,neutral:true,indicator:true,cy_fault:false,ffb_preference:true,qualified:true};
const e=(type,t,extra={})=>({type,t,...extra});
const confirm=(t,extra={})=>e('confirm',t,{fresh:true,ack:true,armed:true,...extra});
{
 const r=evaluate(init,[e('marker_prepare',0),e('commit_ok',10,{verified:true}),e('arm',1000,{fresh:true}),confirm(1020),e('stop',1040)]);
 eq(r.state,'FAILSAFE','STOP after ARM');eq(r.ffb_authorized,false,'zero authority after stop');eq(r.marker,true,'unclean marker retained');
 const b=evaluate({...init,marker:r.marker,locked:r.locked},[e('boot',0),e('arm',1000,{fresh:true}),confirm(1020)]);
 eq(b.state,'ARMED','traction can arm without FFB after explicit fresh gesture');eq(b.ffb_authorized,false,'no force after reboot');
}
{
 const r=evaluate({...init,state:'FAILSAFE',cy_fault:true},[e('ps_press',0),e('ps_release',2000),e('arm',3000,{fresh:true}),confirm(3020),e('cyd_return',3040)]);
 eq(r.mode,'DEGRADED_CYD','CYD return does not restore normal');eq(r.ffb_authorized,false,'degraded FFB off');
 const fail=evaluate({...r,state:'ARMED'},[e('indicator_lost',0)]);eq(fail.state,'FAILSAFE','indicator loss stops');eq(fail.ffb_authorized,false,'indicator loss no force');
}
console.log(JSON.stringify({status:'abstract_v4_session_and_policy_integration_only',checks,limitations:'No real ESP-NOW, no full handshake transport, no native firmware or HIL.'},null,2));
