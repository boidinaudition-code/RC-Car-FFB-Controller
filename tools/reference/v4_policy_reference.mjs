import fs from 'node:fs';
import assert from 'node:assert/strict';
export function evaluate(initial,events){
 let s={stored_preference:initial.ffb_preference??false,marker_verified:initial.marker===true,commit_kind:null,commit_preference:null,gain:30,profile:0,brightness:80,dirty:false,writes:0,locked:false,marker:false,marker_ambiguous:false,qualified:false,ffb_authorized:false,transition:false,accepted:false,busy:false,confirm_save:false,save_failed:false,...initial},ps=null,lastRise=null,lastGain=null,transitionAt=null,awaitSafe=false,armAt=null,psDown=initial.ps_down===true,psReady=initial.ps_down!==true,normalExit=false;
 const gains=[30,50,40];
 const profileGains=()=>[...s.profile_gains];
 s.profile_gains=initial.profile_gains?[...initial.profile_gains]:gains.map((g,i)=>i===s.profile?s.gain:g);
 const snapshot=()=>({preference:s.ffb_preference,profile:s.profile,brightness:s.brightness,profile_gains:profileGains()});
 let saved=initial.saved_settings?structuredClone(initial.saved_settings):{...snapshot(),preference:s.stored_preference};
 let commitSnapshot=null;
 const equal=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
 const changed=()=>!equal(snapshot(),saved);
 const stop=()=>{if(s.state==="ARMED"||s.state==="ARM_PENDING")s.vehicle_disarmed=false;normalExit=false;armAt=null;psReady=false;s.state="FAILSAFE";s.mode="NORMAL";s.ffb_authorized=false;s.locked=true;s.transition=false;s.confirm_save=false;ps=null;lastGain=null;awaitSafe=false};
 const okPs=()=>s.state==="FAILSAFE"&&s.cy_fault&&s.healthy&&s.vehicle_disarmed&&s.neutral&&s.indicator;
 const commit=(kind="ordinary")=>{s.writes++;s.busy=true;s.commit_kind=kind;s.commit_preference=s.ffb_preference;commitSnapshot=snapshot();lastGain=null;s.confirm_save=false};
 const grid=(v,min,max,step)=>Number.isInteger(v)&&v>=min&&v<=max&&(v-min)%step===0;
 const modeHealthy=()=>s.healthy&&s.neutral&&(s.mode==="DEGRADED_CYD"?s.indicator:!s.cy_fault);
 // Group simultaneous events: STOP/fault/SELECT/Carré dominate all edits and ARM.
 const priority={stop:0,other_fault:0,cyd_fault:0,indicator_lost:0,select:1,square:2,neutral_lost:0,vehicle_unknown:0,boot:0};
 let groups=new Map();for(const e of events){if(!groups.has(e.t))groups.set(e.t,[]);groups.get(e.t).push(e)}
 events=[...groups.entries()].sort((a,b)=>a[0]-b[0]).flatMap(([t,es])=>{let critical=es.some(e=>Object.hasOwn(priority,e.type));return es.filter(e=>!critical||Object.hasOwn(priority,e.type)).sort((a,b)=>(priority[a.type]??9)-(priority[b.type]??9))});
 for(let e of events){let t=e.t;s.accepted=false;if(s.state==="ARM_PENDING"&&t-armAt>=150){stop();continue;}if(ps!==null&&!okPs())ps=null;if(s.transition&&t-transitionAt>=500)s.transition=false;
  if(e.type==="tick"&&lastGain!==null&&s.state==="DISARMED"&&s.mode==="NORMAL"&&s.healthy&&!s.cy_fault&&s.vehicle_disarmed&&!awaitSafe&&!s.busy&&t-lastGain>=750)commit();
  switch(e.type){
   case "gain": if(grid(e.value,0,100,5)&&s.healthy&&!s.cy_fault&&!awaitSafe&&s.mode==="NORMAL"&&!s.busy&&(s.state==="DISARMED"||s.state==="ARMED"&&(e.value<=s.gain||s.gain_qualified&&!s.locked&&e.value===s.gain+5&&(lastRise===null||t-lastRise>=250)))){if(s.state==="ARMED"&&e.value>s.gain)lastRise=t;s.gain=e.value;s.profile_gains[s.profile]=e.value;s.dirty=true;s.accepted=true;if(s.state==="DISARMED")lastGain=t;}break;
   case "profile": if(grid(e.value,0,2,1)&&s.healthy&&!s.cy_fault&&!s.busy&&s.mode==="NORMAL"&&s.state==="ARMED"&&s.profile_qualified&&!s.transition&&!s.locked){s.profile=e.value;s.gain=s.profile_gains[s.profile];s.transition=true;transitionAt=t;s.dirty=true;s.accepted=true;}break;
   case "brightness": if(grid(e.value,0,100,10)&&s.healthy&&!s.cy_fault&&!s.busy&&s.mode==="NORMAL"&&s.state==="ARMED"&&s.brightness_qualified){s.brightness=e.value;s.dirty=true;s.accepted=true;}break;
   case "effect": case "curve": break;
   case "cyd_fault":s.cy_fault=true;if(s.mode==="NORMAL")stop();break;
   case "ps_press":if(!psDown&&psReady&&okPs())ps=t;psDown=true;break;
   case "ps_release":if(psDown&&ps!==null&&t-ps>=2000&&okPs()){s.mode="DEGRADED_CYD";s.state="DISARMED";s.ffb_authorized=false;}ps=null;psDown=false;psReady=true;break;
   case "neutral_lost":s.neutral=false;ps=null;if(s.state==="ARM_PENDING")stop();break;
   case "neutral_restored":s.neutral=true;break;
   case "vehicle_unknown":s.vehicle_disarmed=false;ps=null;if(s.state==="ARM_PENDING")stop();break;
   case "vehicle_confirmed":s.vehicle_disarmed=true;break;
   case "cyd_return":s.cy_fault=false;ps=null;break;
   case "other_fault":s.healthy=false;stop();break;
   case "indicator_lost":s.indicator=false;ps=null;if(s.mode==="DEGRADED_CYD")stop();break;
   case "stop":stop();break;
   case "select":if(s.state==="FAILSAFE"){ps=null;break;}armAt=null;s.ffb_authorized=false;s.transition=false;s.state="DISARMED";awaitSafe=true;lastGain=null;ps=null;break;
   case "vehicle_safe":if(awaitSafe){awaitSafe=false;s.vehicle_disarmed=true;if(s.mode==="DEGRADED_CYD"){s.mode="NORMAL";if(s.cy_fault)s.state="FAILSAFE";}if(s.state==="DISARMED"&&s.healthy&&!s.cy_fault){normalExit=true;s.confirm_save=s.dirty;if(!s.dirty&&s.marker&&!s.busy&&!s.locked)commit("ordinary");}}break;
   case "boot":s.state="DISARMED";s.mode="NORMAL";s.ffb_authorized=false;if(["marker","ack","clear","clear_ack"].includes(s.commit_kind))s.marker_ambiguous=true;s.locked=s.marker||s.marker_ambiguous;s.ffb_preference=s.stored_preference;s.profile=saved.profile;s.profile_gains=[...saved.profile_gains];s.gain=s.profile_gains[s.profile];s.brightness=saved.brightness;commitSnapshot=null;s.save_failed=false;s.marker_verified=false;s.transition=false;s.busy=false;s.commit_kind=null;s.commit_preference=null;s.dirty=false;s.confirm_save=false;normalExit=false;ps=null;psReady=false;psDown=false;armAt=null;awaitSafe=false;lastGain=null;lastRise=null;break;
   case "marker_prepare":if(s.state==="DISARMED"&&s.mode==="NORMAL"&&s.healthy&&!s.cy_fault&&s.vehicle_disarmed&&!awaitSafe&&!s.locked&&!s.busy&&s.qualified&&s.ffb_preference){commit("marker");s.marker_verified=false;}break;
   case "arm":if(e.fresh&&s.state==="DISARMED"&&modeHealthy()&&s.vehicle_disarmed&&!awaitSafe&&!s.busy&&!s.confirm_save&&!s.dirty&&!s.save_failed&&(s.mode==="DEGRADED_CYD"?s.indicator:!s.cy_fault&&(!s.ffb_preference||s.locked||!s.qualified||s.marker_verified))){s.state="ARM_PENDING";armAt=t;s.accepted=true;s.ffb_authorized=false;}break;
   case "confirm":if(s.state==="ARM_PENDING"&&e.fresh===true&&e.ack===true&&e.armed===true&&modeHealthy()){s.state="ARMED";s.ffb_authorized=s.mode==="NORMAL"&&s.ffb_preference&&s.qualified&&!s.locked&&s.marker_verified;}break;
   case "square":s.ffb_authorized=false;s.ffb_preference=false;s.locked=true;s.dirty=true;s.transition=false;break;
   case "acknowledge":if(s.state==="DISARMED"&&s.mode==="NORMAL"&&s.healthy&&!s.cy_fault&&s.vehicle_disarmed&&!awaitSafe&&!s.busy)commit("ack");break;
   case "edit_commit":if(s.state==="DISARMED"&&s.mode==="NORMAL"&&!s.busy&&s.healthy&&!s.cy_fault&&s.vehicle_disarmed&&!awaitSafe)commit();break;
   case "commit_ok":if(s.busy&&e.verified===true&&s.state==="DISARMED"&&s.mode==="NORMAL"&&s.healthy&&!s.cy_fault&&s.vehicle_disarmed&&!awaitSafe){let k=s.commit_kind,stored=s.commit_preference,record=commitSnapshot;s.busy=false;commitSnapshot=null;s.commit_kind=null;s.commit_preference=null;s.save_failed=false;if(k==="marker"){s.marker=true;s.marker_verified=true;}else if(k==="clear"||k==="clear_ack"){s.marker=false;s.marker_verified=false;s.marker_ambiguous=false;if(k==="clear_ack"&&stored===s.ffb_preference&&!changed())s.locked=false;normalExit=false;}else{saved=record;s.stored_preference=stored;s.dirty=changed();if(!s.dirty&&(k==="ack"||normalExit&&s.marker)){commit(k==="ack"?"clear_ack":"clear");}}}break;
   case "commit_failed":if(s.busy){if(["marker","ack","clear","clear_ack"].includes(s.commit_kind)){s.marker_ambiguous=true;s.locked=true;s.marker_verified=false;}s.busy=false;s.commit_kind=null;s.commit_preference=null;commitSnapshot=null;s.dirty=true;s.save_failed=true;}break;
  }
  if(ps!==null&&!okPs())ps=null;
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
let assertions=0;for(const c of fixture.cases){const actual=evaluate(c.initial,c.events);for(const [k,v] of Object.entries(c.expected)){assert.deepEqual(actual[k],v,c.id+' '+k);assertions++}}
assert.equal(blend(.02,.04,0),.02);assert.equal(blend(.02,.04,250),.03);assert.equal(blend(.02,.04,500),.04);
let u=0;for(let i=0;i<50;i++){u=ramp(u,.05,.05,.01);assert(Math.abs(u)<=.05);assert(Math.abs(u-(i+1)*.0005)<1e-12)}
assert(Math.abs(u-.025)<1e-12);assert.equal(ramp(.025,.04,.01,.01),.01);assert.equal(ramp(.025,-.04,.05,.01),0);assert.equal(ramp(.025,.04,.05,.01,true),0);assert.equal(Math.trunc(ramp(0,.05,.05,.01)*1000),0);assert.equal(Math.trunc(ramp(.0005,.05,.05,.01)*1000),1);
console.log(JSON.stringify({status:'abstract_policy_reference_only',cases:fixture.cases.length,field_assertions:assertions,additional_native_hil_oracles:fixture.integration.length,ramp_checks:109},null,2));
