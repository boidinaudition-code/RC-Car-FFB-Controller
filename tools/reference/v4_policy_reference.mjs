import fs from 'node:fs';
import assert from 'node:assert/strict';
function evaluate(initial,events){
 let s={gain:30,profile:0,brightness:80,dirty:false,writes:0,locked:false,marker:false,marker_ambiguous:false,qualified:false,ffb_authorized:false,transition:false,accepted:false,busy:false,confirm_save:false,save_failed:false,...initial},ps=null,lastRise=null,lastGain=null,transitionAt=null,awaitSafe=false;
 const stop=()=>{s.state="FAILSAFE";s.mode="NORMAL";s.ffb_authorized=false;s.locked=true;s.transition=false;s.confirm_save=false;ps=null;lastGain=null;awaitSafe=false};
 const okPs=()=>s.state==="FAILSAFE"&&s.cy_fault&&s.healthy&&s.vehicle_disarmed&&s.neutral&&s.indicator;
 const commit=()=>{s.writes++;s.busy=true;lastGain=null;s.confirm_save=false};
 for(let e of events){let t=e.t;s.accepted=false;if(s.transition&&t-transitionAt>=500)s.transition=false;
  if(e.type==="tick"&&lastGain!==null&&s.state==="DISARMED"&&!s.busy&&t-lastGain>=750)commit();
  switch(e.type){
   case "gain": if(s.mode==="NORMAL"&&!s.busy&&(s.state==="DISARMED"||s.state==="ARMED"&&(e.value<=s.gain||s.gain_qualified&&!s.locked&&e.value===s.gain+5&&(lastRise===null||t-lastRise>=250)))){if(s.state==="ARMED"&&e.value>s.gain)lastRise=t;s.gain=e.value;s.dirty=true;s.accepted=true;if(s.state==="DISARMED")lastGain=t;}break;
   case "profile": if(s.mode==="NORMAL"&&s.state==="ARMED"&&s.profile_qualified&&!s.transition&&!s.locked){s.profile=e.value;s.transition=true;transitionAt=t;s.dirty=true;s.accepted=true;}break;
   case "brightness": if(s.mode==="NORMAL"&&s.state==="ARMED"&&s.brightness_qualified){s.brightness=e.value;s.dirty=true;s.accepted=true;}break;
   case "effect": case "curve": break;
   case "cyd_fault":s.cy_fault=true;if(s.mode==="NORMAL")stop();break;
   case "ps_press":if(okPs())ps=t;break;
   case "ps_release":if(ps!==null&&t-ps>=2000&&okPs()){s.mode="DEGRADED_CYD";s.state="DISARMED";s.ffb_authorized=false;}ps=null;break;
   case "cyd_return":s.cy_fault=false;ps=null;break;
   case "other_fault":s.healthy=false;stop();break;
   case "indicator_lost":s.indicator=false;if(s.mode==="DEGRADED_CYD")stop();break;
   case "stop":stop();break;
   case "select":s.ffb_authorized=false;s.transition=false;s.state="DISARMED";awaitSafe=true;lastGain=null;ps=null;break;
   case "vehicle_safe":if(awaitSafe){awaitSafe=false;s.vehicle_disarmed=true;if(s.mode==="DEGRADED_CYD"){s.mode="NORMAL";if(s.cy_fault)s.state="FAILSAFE";}if(s.state==="DISARMED"&&s.healthy&&!s.cy_fault)s.confirm_save=s.dirty;}break;
   case "boot":s.state="DISARMED";s.mode="NORMAL";s.ffb_authorized=false;s.locked=s.marker||s.marker_ambiguous;s.transition=false;break;
   case "marker_prepare":if(s.state==="DISARMED"&&!s.locked&&!s.busy&&s.qualified&&s.ffb_preference){s.marker=true;s.writes++;}break;
   case "arm":if(e.fresh&&s.state==="DISARMED"&&s.healthy&&s.neutral&&!s.busy&&!s.confirm_save&&(s.mode==="DEGRADED_CYD"?s.indicator:!s.cy_fault&&(!s.ffb_preference||s.locked||!s.qualified||s.marker))){s.state="ARM_PENDING";s.accepted=true;s.ffb_authorized=false;}break;
   case "confirm":if(s.state==="ARM_PENDING"){s.state="ARMED";s.ffb_authorized=s.mode==="NORMAL"&&s.ffb_preference&&s.qualified&&!s.locked&&s.marker;}break;
   case "square":s.ffb_authorized=false;s.ffb_preference=false;s.locked=true;s.dirty=true;s.transition=false;break;
   case "acknowledge":if(s.state==="DISARMED"&&s.healthy){s.locked=false;s.marker=false;s.marker_ambiguous=false;s.writes++;}break;
   case "edit_commit":if(s.state==="DISARMED"&&s.mode==="NORMAL"&&!s.busy&&s.healthy&&!s.cy_fault)commit();break;
   case "commit_failed":s.busy=false;s.dirty=true;s.save_failed=true;break;
  }
  if(s.state!=="ARMED"||s.mode==="DEGRADED_CYD")s.ffb_authorized=false;
 }
 return s;
}
function blend(a,b,elapsed){return a+(b-a)*Math.max(0,Math.min(1,elapsed/500))}
function ramp(previous,target,limit,dt,stop=false){
 if(stop)return 0;
 target=Math.max(-limit,Math.min(limit,target));previous=Math.max(-limit,Math.min(limit,previous));
 if(previous*target<0)return 0;
 if(Math.abs(target)<=Math.abs(previous))return target;
 return Math.sign(target)*Math.min(Math.abs(target),Math.abs(previous)+.05*dt);
}
const fixture=JSON.parse(fs.readFileSync('tests/fixtures/v4/behavior-v1.json','utf8'));
let assertions=0;for(const c of fixture.cases){const actual=evaluate(c.initial,c.events);for(const [k,v] of Object.entries(c.expected)){assert.equal(actual[k],v,c.id+' '+k);assertions++}}
assert.equal(blend(.02,.04,0),.02);assert.equal(blend(.02,.04,250),.03);assert.equal(blend(.02,.04,500),.04);
let u=0;for(let i=0;i<50;i++){u=ramp(u,.05,.05,.01);assert(Math.abs(u)<=.05);assert(Math.abs(u-(i+1)*.0005)<1e-12)}
assert(Math.abs(u-.025)<1e-12);assert.equal(ramp(.025,.04,.01,.01),.01);assert.equal(ramp(.025,-.04,.05,.01),0);assert.equal(ramp(.025,.04,.05,.01,true),0);assert.equal(Math.trunc(ramp(0,.05,.05,.01)*1000),0);assert.equal(Math.trunc(ramp(.0005,.05,.05,.01)*1000),1);
console.log(JSON.stringify({status:'abstract_policy_reference_only',cases:fixture.cases.length,field_assertions:assertions,additional_native_hil_oracles:fixture.integration.length,ramp_checks:109},null,2));
