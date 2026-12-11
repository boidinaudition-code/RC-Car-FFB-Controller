import {model} from './ffb_reference.mjs';

function simulate(model,reg,spec){
 const s={state:"DISARMED",nonce:1,epoch:0,phase:"HELLO",seq:1,lastRx:null,lastAck:null,ack:0,tx:new Map(),startAt:null,consumed:false,armAt:null,armSeq:0,run:false,ffb:0,remote:"UNKNOWN",fault:null,neutralSince:0};
 const v={state:"DISARMED",nonce:0,epoch:0,offer:null,seq:0,lastRx:null,ack:0,tx:new Map(),neutralSince:null,armAt:null,run:false,accel:0,fault:null};
 const c={last:null,render:0,lastHealthy:0,available:false};
 let now=0,nonce=1,epoch=0,queue=[],events=[],trace=[],arms=0,runTicks=0,firstRun=null,lastRun=null,peak=0,violations=[],dropped=0,rejected=0,accepted=0,seed=spec.seed??12345,oldRun=null,stopTimes=[],stopReason=null;
 let controls={start:false,x:0,accel:0,brake:0,ffb:true,usb:true,imu:true,nc:true,config:true,render:true,sPower:true,vPower:true,dropCommand:false,dropTelemetry:false,dropStop:false,dropArm:false,dropArmedTelemetry:false,freezeAck:false,corruptCommand:false,dropSnapshot:false,delayCommand:4,delayTelemetry:4,randomLoss:0,randomJitter:0,localCap:20,gain:30,cap:50};
 let lastSnapshot=0,ackFreeze=null,ff=model(reg,0),lastHello=-100,helloAt=0,heldStart=false;
 function rand(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296}
 function log(node,event,extra={}){events.push({t:now,node,event,...extra})}
 function send(p,delay=4){
  const cmd=p.type==="COMMAND",tel=p.type==="TELEMETRY";
  if((cmd&&controls.dropCommand)||(tel&&controls.dropTelemetry)||(cmd&&p.stop&&controls.dropStop)||(cmd&&p.arm&&controls.dropArm)||(tel&&p.state==="ARMED"&&controls.dropArmedTelemetry)||((cmd||tel)&&controls.randomLoss&&rand()<controls.randomLoss)){dropped++;return}
  if(cmd&&controls.corruptCommand)p={...p,corrupt:true};
  if((cmd||tel)&&controls.randomJitter)delay+=Math.floor(rand()*controls.randomJitter);
  queue.push({at:now+delay,p});
 }
 function resetS(state,reason){
  s.state=state;s.run=false;s.ffb=0;ff.reset();s.fault=reason;s.remote="UNKNOWN";s.nonce=++nonce;s.epoch=0;s.phase="HELLO";s.seq=1;s.lastRx=null;s.lastAck=null;s.prevAck=0;s.imuSample=null;s.ack=0;s.tx.clear();s.armAt=null;s.armSeq=0;s.startAt=null;s.consumed=controls.start;s.neutralSince=now;lastHello=now-100;helloAt=now;log("S",state,{reason});
 }
 function stopS(reason,disarm=false){
  if(s.epoch){send({type:"COMMAND",nonce:s.nonce,epoch:s.epoch,seq:++s.seq,ack:s.ack,stop:!disarm,disarm,x:0,accel:0,brake:0},controls.delayCommand)}
  resetS(disarm?"DISARMED":"FAILSAFE",reason);stopReason=reason;
 }
 function stopV(reason,disarm=false){
  if(v.run)stopTimes.push({t:now,last_valid_command:v.lastRx,reason});
  v.state=disarm?"DISARMED":"FAILSAFE";v.run=false;v.accel=0;v.fault=reason;v.epoch=0;v.nonce=0;v.offer=null;v.lastRx=null;v.ack=0;v.tx.clear();v.armAt=null;v.neutralSince=null;log("V",v.state,{reason});
 }
 function tel(){
  let ack=v.ack;if(controls.freezeAck){if(ackFreeze===null)ackFreeze=ack;ack=ackFreeze}else ackFreeze=null;
  let p={type:"TELEMETRY",nonce:v.nonce,epoch:v.epoch,seq:++v.seq,ack,state:v.state,imu:controls.imu, sample:{ax:v.accel?1:0,ay:v.run&&controls.x?2*Math.sign(controls.x):0,az:0,r:v.run&&controls.x?.8*Math.sign(controls.x):0}};v.tx.set(p.seq,now);send(p,controls.delayTelemetry);
 }
 function cmd(arm=false){
  let p={type:"COMMAND",nonce:s.nonce,epoch:s.epoch,seq:++s.seq,ack:s.ack,arm,run:s.state==="ARMED",x:controls.x,accel:Math.floor(controls.accel*20/100),brake:controls.brake};s.tx.set(p.seq,now);if(arm){s.armSeq=p.seq;arms++;log("S","ARM_TX",{seq:p.seq})}if(p.run)oldRun={...p};send(p,controls.delayCommand);
 }
 function receive(p){
  if(p.corrupt){rejected++;return}
  if(p.type==="HELLO"&&controls.vPower&&!v.epoch){
   if(!v.offer)v.offer={nonce:p.nonce,epoch:++epoch,at:now};
   if(v.offer.nonce===p.nonce)send({type:"OFFER",nonce:p.nonce,epoch:v.offer.epoch});
  }else if(p.type==="OFFER"&&controls.sPower&&s.phase==="HELLO"&&p.nonce===s.nonce){
   s.epoch=p.epoch;s.phase="CONFIRM";s.tx.set(1,now);send({type:"CONFIRM",nonce:s.nonce,epoch:s.epoch,seq:1});
  }else if(p.type==="CONFIRM"&&controls.vPower&&v.offer&&p.nonce===v.offer.nonce&&p.epoch===v.offer.epoch){
   v.nonce=p.nonce;v.epoch=p.epoch;v.offer=null;v.seq=0;v.ack=1;v.lastRx=now;v.neutralSince=null;v.tx.clear();tel();log("V","SESSION",{epoch:v.epoch});
  }else if(p.type==="COMMAND"&&controls.vPower){
   if(!v.epoch||p.nonce!==v.nonce||p.epoch!==v.epoch||p.seq<=v.ack){rejected++;return}
   if(p.stop||p.disarm){stopV(p.stop?"STOP":"SELECT",!p.stop);return}
   if(!v.tx.has(p.ack)||now-v.tx.get(p.ack)>=120){rejected++;return}
   v.ack=p.seq;v.lastRx=now;accepted++;
   let neutral=p.x===0&&p.accel===0&&p.brake===0;
   if(neutral&&!p.run){if(v.neutralSince===null)v.neutralSince=now}else v.neutralSince=null;
   if(v.state==="FAILSAFE"&&controls.nc&&controls.imu&&controls.config&&v.neutralSince!==null&&now-v.neutralSince>=500){v.state="DISARMED";v.fault=null;log("V","RECOVERED")}
   if(p.arm){
    if(v.state==="DISARMED"&&neutral&&controls.nc&&controls.imu&&controls.config&&v.neutralSince!==null&&now-v.neutralSince>=500){v.state="ARMED";v.armAt=now;log("V","ARM_ACCEPT")}
    else stopV("ARM_REFUSED",v.state==="DISARMED");
   }else if(v.state==="ARMED"){
    if(p.run){v.run=true;v.accel=p.brake?0:Math.min(p.accel,controls.localCap*10)}
    else if(v.run){stopV("NO_RUN",true)}
    else if(!neutral){stopV("PENDING_MOVEMENT")}
   }else if(p.run){stopV("UNAUTHORIZED_RUN",v.state==="DISARMED")}
  }else if(p.type==="TELEMETRY"&&controls.sPower){
   if(!s.epoch||p.nonce!==s.nonce||p.epoch!==s.epoch||p.seq<=s.ack||!s.tx.has(p.ack)||now-s.tx.get(p.ack)>=150){rejected++;return}
   if(p.ack<(s.prevAck??0)){rejected++;return}
   if(s.phase==="CONFIRM"&&p.seq!==1){rejected++;return}
   if(s.lastAck===null||p.ack>(s.prevAck??0)){s.lastAck=now;s.prevAck=p.ack}
   s.ack=p.seq;s.lastRx=now;s.remote=p.state;s.imuSample=p.sample;accepted++;
   if(s.phase==="CONFIRM"){s.phase="ACTIVE";log("S","SESSION",{epoch:s.epoch})}
   if((s.state==="ARMED"||s.state==="ARM_PENDING")&&(!p.imu||p.state==="FAILSAFE"||(s.state==="ARMED"&&p.state!=="ARMED"))){stopS("REMOTE_FAULT");return}
   if(s.state==="ARM_PENDING"&&p.state==="ARMED"&&p.ack>=s.armSeq){s.state="ARMED";log("S","ARM_CONFIRMED")}
  }else if(p.type==="SNAPSHOT"){
   if(controls.render){c.last=now;c.render++;c.available=true;lastSnapshot=p.seq}
  }else if(p.type==="STATUS"&&controls.sPower&&p.render>c.lastHealthyCounter){c.lastHealthy=now;c.lastHealthyCounter=p.render}
 }
 c.lastHealthyCounter=0;
 function change(e){
  if(e.set){Object.assign(controls,e.set);log("TEST","INPUT",e.set)}
  if(e.action==="GT")stopS("GT");
  if(e.action==="SELECT")stopS("SELECT",true);
  if(e.action==="square"){controls.ffb=false;s.ffb=0;ff.reset()}
  if(e.action==="resetS"){resetS("DISARMED","RESET");s.prevAck=0;controls.ffb=false}
  if(e.action==="resetV"){stopV("RESET",true)}
  if(e.action==="replay"&&oldRun)send({...oldRun},4);
  if(e.action==="resetC"){c.last=null;c.available=false;c.render=0;c.lastHealthyCounter=0;if(s.state==="ARMED"||s.state==="ARM_PENDING")stopS("CYD_EPOCH")}
 }
 for(now=0;now<=spec.duration;now++){
  // Deadlines precede arrivals at same simulated instant.
  if(v.offer&&now-v.offer.at>=500)v.offer=null;
  if(v.epoch&&v.lastRx!==null&&now-v.lastRx>=120)stopV("COMMAND_TIMEOUT",v.state==="DISARMED");
  if(v.state==="ARMED"&&!v.run&&now-v.armAt>=150)stopV("RUN_TIMEOUT");
  if(s.phase==="ACTIVE"&&((s.lastRx!==null&&now-s.lastRx>=150)||(s.lastAck!==null&&now-s.lastAck>=150)))stopS(s.lastAck!==null&&now-s.lastAck>=150&&now-s.lastRx<150?"ACK_TIMEOUT":"TELEMETRY_TIMEOUT",s.state==="DISARMED");
  if(s.phase!=="ACTIVE"&&now-helloAt>=500){resetS(s.state,"HANDSHAKE_RETRY");s.prevAck=0}
  if(s.state==="ARM_PENDING"&&now-s.armAt>=150)stopS("ARM_TIMEOUT");
  if(c.last!==null&&now-c.last>=500)c.available=false;
  if((s.state==="ARMED"||s.state==="ARM_PENDING")&&now-c.lastHealthy>=1000)stopS("CYD_TIMEOUT");
  for(let e of spec.events.filter(e=>e.t===now))change(e);
  if(!controls.vPower){if(v.epoch||v.run)stopV("POWER");v.state="BOOT"}
  else if(v.state==="BOOT")v.state="DISARMED";
  if(!controls.sPower){if(s.epoch||s.run)resetS("BOOT","POWER");s.state="BOOT";s.ffb=0}
  else if(s.state==="BOOT"){resetS("DISARMED","RESET");s.prevAck=0;controls.ffb=false}
  if(v.state==="ARMED"&&(!controls.nc||!controls.imu||!controls.config))stopV(!controls.nc?"NC":!controls.imu?"IMU":"CONFIG");
  if((s.state==="ARMED"||s.state==="ARM_PENDING")&&(!controls.usb||!controls.config||(s.state==="ARM_PENDING"&&(controls.x||controls.accel||controls.brake))))stopS(!controls.usb?"USB":!controls.config?"CONFIG":"PENDING_MOVEMENT");
  let due=queue.filter(q=>q.at===now);queue=queue.filter(q=>q.at!==now);for(let q of due)receive(q.p);
  if(controls.x||controls.accel||controls.brake)s.neutralSince=now;
  if(!controls.start){s.startAt=null;s.consumed=false}else if(!heldStart&&!s.consumed)s.startAt=now;
  heldStart=controls.start;
  if(s.state==="FAILSAFE"&&s.phase==="ACTIVE"&&s.remote==="DISARMED"&&controls.usb&&controls.config&&controls.imu&&controls.nc&&c.available&&now-c.lastHealthy<1000&&!controls.start&&now-s.neutralSince>=500){s.state="DISARMED";s.fault=null;log("S","RECOVERED")}
  if(controls.sPower&&s.phase==="HELLO"&&now-lastHello>=100){lastHello=now;send({type:"HELLO",nonce:s.nonce})}
  let armedThisTick=false;
  if(s.state==="DISARMED"&&s.startAt!==null&&!s.consumed&&now-s.startAt>=1000){
   s.consumed=true;
   if(s.phase==="ACTIVE"&&s.remote==="DISARMED"&&controls.usb&&controls.imu&&controls.config&&controls.nc&&c.available&&now-c.lastHealthy<1000&&now-s.neutralSince>=500){s.state="ARM_PENDING";s.armAt=now;cmd(true);armedThisTick=true}
  }
  if(now%20===0){if(s.phase==="ACTIVE"&&!armedThisTick&&controls.sPower)cmd();if(v.epoch&&controls.vPower)tel()}
  if(now%50===0&&controls.sPower&&!controls.dropSnapshot)send({type:"SNAPSHOT",seq:now/50+1},2);
  if(now%200===0&&c.available&&controls.render)send({type:"STATUS",render:c.render,seq:lastSnapshot},2);
  s.run=s.state==="ARMED"&&controls.sPower;
  if(s.run&&!events.some(e=>e.node==="S"&&e.event==="ARM_CONFIRMED"))violations.push([now,"run_without_confirmation"]);
  if(now%10===0){let o=ff.step({t:now,x:controls.x/1000,ax:s.imuSample?.ax??0,ay:s.imuSample?.ay??0,az:s.imuSample?.az??0,r:s.imuSample?.r??0,age:s.lastRx===null?150:now-s.lastRx,imu_age:4,gain:controls.gain,cap:controls.cap,allowed:s.run&&controls.ffb,input_valid:controls.usb,imu_valid:!!s.imuSample&&controls.imu});s.ffb=o.command}
  if(!s.run||!controls.ffb)s.ffb=0;
  if(v.run){runTicks++;if(firstRun===null)firstRun=now;lastRun=now}
  peak=Math.max(peak,Math.abs(s.ffb));
  if(v.run&&(v.state!=="ARMED"||!v.epoch||!controls.vPower||!controls.nc||!controls.imu||!controls.config||now-v.lastRx>=120))violations.push([now,"unsafe_car"]);
  if(s.ffb&&(!s.run||!controls.ffb||Math.abs(s.ffb)>Math.floor(controls.cap*controls.gain/100)))violations.push([now,"unsafe_ffb"]);
  if(v.accel>controls.localCap*10||v.accel>200)violations.push([now,"accel_bound"]);
  if(now%20===0||spec.probes.includes(now))trace.push({t:now,s:s.state,v:v.state,run:v.run,ffb:s.ffb,accel:v.accel,cyd:c.available,remote:s.remote,arms});
 }
 return {id:spec.id,arms,firstRun,lastRun,runTicks,peak,dropped,rejected,accepted,stopReason,stopTimes,violations,events,trace};
}

function buildInternal(model,reg){
 const boot=[{t:800,set:{start:true}},{t:1900,set:{start:false}},{t:2000,set:{x:350,accel:500}}];
 const base=(id,extra=[],duration=3600,probes=[])=>({id,duration,events:[...boot,...extra],probes});
 const specs=[
 base("nominal",[{t:2400,action:"SELECT"},{t:2500,set:{x:0,accel:0}}]),
 base("command_loss",[{t:2400,set:{dropCommand:true}}]),
 base("telemetry_loss",[{t:2400,set:{dropTelemetry:true}}]),
 base("stop_lost",[{t:2400,set:{dropStop:true}},{t:2400,action:"GT"}]),
 base("ack_frozen",[{t:2400,set:{freezeAck:true}}]),
 base("usb_detach",[{t:2400,set:{usb:false}}]),
 base("paddles_ignored",[{t:2100,set:{leftPaddle:true,rightPaddle:true}},{t:2400,set:{leftPaddle:false,rightPaddle:false}}]),
 base("nc_open",[{t:2400,set:{nc:false}}]),
 base("imu_invalid",[{t:2400,set:{imu:false}}]),
 base("cyd_stalled",[{t:2400,set:{render:false}}],4000),
 base("station_reset",[{t:2400,action:"resetS"}]),
 base("car_reset_replay",[{t:2400,action:"resetV"},{t:2410,action:"replay"}]),
 base("cyd_reset",[{t:2400,action:"resetC"}]),
 base("crc_bad",[{t:2400,set:{corruptCommand:true}}]),
 base("brake_priority",[{t:2200,set:{brake:1000}},{t:2400,action:"SELECT"}],3600,[2300]),
 base("ffb_off",[{t:2400,action:"square"}],3600,[2400,2600]),
 base("car_power_loss",[{t:2400,set:{vPower:false}}]),
 base("config_fault",[{t:2400,set:{config:false}}]),
 base("gain_down",[{t:2400,set:{gain:5}}],3600,[2400,2500]),
 {id:"arm_lost",duration:3600,events:[{t:0,set:{dropArm:true}},{t:800,set:{start:true}}],probes:[]},
 {id:"arm_confirmation_lost",duration:3600,events:[{t:0,set:{dropArmedTelemetry:true}},{t:800,set:{start:true}}],probes:[]},
 {id:"start_held_at_reset",duration:3600,events:[{t:0,set:{start:true}},{t:0,action:"resetS"}],probes:[]},
 base("reconnect_no_rearm",[{t:2400,set:{dropCommand:true,start:true}},{t:2700,set:{dropCommand:false,x:0,accel:0}}],4500),
 base("explicit_rearm",[{t:2400,action:"SELECT"},{t:2500,set:{x:0,accel:0}},{t:3300,set:{start:true}},{t:4500,set:{start:false}},{t:4600,set:{x:300,accel:500}}],5000),
 base("jitter_loss",[{t:0,set:{randomLoss:.03,randomJitter:12}}],3600)
 ];
 let results=specs.map(s=>simulate(model,reg,s)),checks=[];
 const get=id=>results.find(r=>r.id===id);
 function check(id,ok){if(!ok)throw Error(id+" "+JSON.stringify(get(id)?.events?.slice(-10)));checks.push(id)}
 for(let r of results)check(r.id+"_invariants",r.violations.length===0);
 check("nominal_order",get("nominal").events.find(e=>e.event==="ARM_TX").t < get("nominal").events.find(e=>e.event==="ARM_ACCEPT").t && get("nominal").events.find(e=>e.event==="ARM_ACCEPT").t < get("nominal").events.find(e=>e.event==="ARM_CONFIRMED").t && get("nominal").events.find(e=>e.event==="ARM_CONFIRMED").t < get("nominal").firstRun);
 check("stale_replay_rejected",get("car_reset_replay").rejected>0);
 check("jitter_loss_exercised",get("jitter_loss").dropped>0&&get("jitter_loss").firstRun!==null);
 for(let id of ["nominal","command_loss","telemetry_loss","stop_lost","ack_frozen","usb_detach","nc_open","imu_invalid","cyd_stalled","station_reset","car_reset_replay","cyd_reset","crc_bad","car_power_loss","config_fault","reconnect_no_rearm"]){let r=get(id);check(id,r.firstRun!==null&&r.lastRun<r.trace.at(-1).t&&r.arms===1)}
 for(let id of ["arm_lost","arm_confirmation_lost","start_held_at_reset"])check(id,get(id).firstRun===null&&get(id).arms<2);
 check("paddles_ignored",get("paddles_ignored").firstRun!==null&&get("paddles_ignored").lastRun===get("paddles_ignored").trace.at(-1).t&&get("paddles_ignored").arms===1&&get("paddles_ignored").trace.filter(r=>r.t>=2100).every(r=>r.run));
 check("brake_priority",get("brake_priority").trace.find(r=>r.t===2300).accel===0);
 check("ffb_off",get("ffb_off").trace.find(r=>r.t===2600).run&&get("ffb_off").trace.find(r=>r.t===2600).ffb===0);
 check("gain_down",Math.abs(get("gain_down").trace.find(r=>r.t===2500).ffb)<=2);
 check("explicit_rearm",get("explicit_rearm").arms===2&&get("explicit_rearm").lastRun>4600);
 for(let id of ["command_loss","stop_lost","crc_bad","station_reset"]){let r=get(id);check(id+"_deadline",r.stopTimes.some(s=>s.reason==="COMMAND_TIMEOUT"&&s.t-s.last_valid_command===120))}
 return {schema:1,status:"abstract_reference_executed_not_native_or_hardware",description:"Simplified object transport, synthetic deterministic nonces, no binary codecs, no wrap/clock drift, no NVS or real rendering, no physical dynamics; synthetic IMU values are sampled at telemetry emission (not raw 208 Hz acquisition); no UI byte protocol, no independent node clocks, no full fault masks or recovery coverage; safety states reduced, not authoritative implementation. FFB mathematical reference reused. Timestamps simulated. Specs and results are independent of hardware.",specs,results,checks};
}
export const buildSystem = reg => buildInternal(model,reg);
