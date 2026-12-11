import {model} from './ffb_reference.mjs';

function buildProfilesInternal(model,p,old,base){
 const fields=["gain_pct","center_pct","damping_pct","lateral_pct","yaw_pct","road_pct"];
 let checks=[];function check(name,condition){if(!condition)throw Error(name);checks.push(name)}
 function replay(reg,id,scenario,cap=50,fixedGain=null){
  let pr=reg.profiles.entries.find(x=>x.id===id),m=model(reg,id),rows=[];
  for(let row of scenario.rows){
   const [t,x,ax,ay,az,r,age,imu_age,, ,allowed,iv,mv]=row;
   let gain=fixedGain??pr.gain_pct;if(scenario.name==="gain_reduction"&&t>=800)gain=10;
   let i={t,x,ax,ay,az,r,age,imu_age,gain,cap,allowed:!!allowed,input_valid:!!iv,imu_valid:!!mv},o=m.step(i);
   if(Math.abs(o.command)>Math.floor(cap*gain/100)||(!i.allowed||!o.valid)&&o.command!==0)throw Error("bound "+scenario.name);
   rows.push([t,o.command,Number(o.saturated),o.limit,Number(o.valid),Number(o.stop_requested)]);
  }
  return {name:scenario.name,rows,peak_permille:Math.max(...rows.map(x=>Math.abs(x[1]))),saturation_ticks:rows.filter(x=>x[2]).length,ticks:rows.length,mean_abs_permille:Math.round(rows.reduce((n,x)=>n+Math.abs(x[1]),0)/rows.length*1000)/1000};
 }
 const profiles=p.profiles.entries.map(pr=>({id:pr.id,key:pr.key,settings:Object.fromEntries(fields.map(k=>[k,pr[k]])),cap_permille:50,cases:base.cases.map(c=>replay(p,pr.id,c))}));
 const oldSoft={key:"SOFT_point6",cases:base.cases.map(c=>replay(old,0,c))};
 const get=(profile,name)=>profile.cases.find(c=>c.name===name);
 for(let pr of profiles){
   check(pr.key+" idle zero",get(pr,"idle").rows.every(r=>r[1]===0));
   check(pr.key+" static knock zero",get(pr,"static_knock").rows.every(r=>r[1]===0));
   check(pr.key+" brake line zero",get(pr,"braking").rows.every(r=>r[1]===0));
   check(pr.key+" symmetric turn",get(pr,"left_turn").rows.every((r,i)=>r[1]===-get(pr,"right_turn").rows[i][1]));
   check(pr.key+" no moderate turn clipping",get(pr,"left_turn").saturation_ticks===0);
   check(pr.key+" stop zero",get(pr,"stop").rows.filter(r=>r[0]>=800).every(r=>r[1]===0));
   check(pr.key+" invalid imu zero",get(pr,"imu_invalid").rows.filter(r=>r[0]>=800).every(r=>r[1]===0));
   check(pr.key+" gain reduction",get(pr,"gain_reduction").rows.filter(r=>r[0]>=800).every(r=>Math.abs(r[1])<=5));
   check(pr.key+" stale telemetry zero",get(pr,"telemetry_aging").rows.filter(r=>r[0]>=1150).every(r=>r[1]===0));
 }
 check("SOFT moderate clipping improved",get(profiles[0],"left_turn").saturation_ticks<get(oldSoft,"left_turn").saturation_ticks);
 check("SOFT rapid clipping improved",get(profiles[0],"rapid_steering").saturation_ticks<get(oldSoft,"rapid_steering").saturation_ticks);
 check("ROUTE firmer than SOFT",get(profiles[1],"wheel_step_left").peak_permille>get(profiles[0],"wheel_step_left").peak_permille);
 check("TERRE stronger road texture",get(profiles[2],"road_moving").peak_permille>get(profiles[0],"road_moving").peak_permille&&get(profiles[2],"road_moving").peak_permille>get(profiles[1],"road_moving").peak_permille);
 let equalGain=p.profiles.entries.map(pr=>({key:pr.key,gain_pct:30,cases:["wheel_step_left","left_turn","road_moving","rapid_steering"].map(name=>{let {rows,...summary}=replay(p,pr.id,base.cases.find(c=>c.name===name),50,30);return summary})}));
 // deterministic stress, no physical vehicle model. 150 cap is hypothetical only.
 let seed=0x5a17c9e3;function rand(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296}
 let stress=[];
 for(let pr of p.profiles.entries){for(let cap of [0,50,150]){let m=model(p,pr.id),peak=0;for(let t=0;t<10000;t+=10){let gain=Math.floor(rand()*21)*5;let allowed=rand()>.03;let i={t,x:2*rand()-1,ax:8*rand()-4,ay:12*rand()-6,az:20*rand()-10,r:8*rand()-4,age:Math.floor(rand()*151),imu_age:Math.floor(rand()*31),gain,cap,allowed,input_valid:rand()>.02,imu_valid:rand()>.02};let o=m.step(i);if(Math.abs(o.command)>Math.floor(cap*gain/100)||(!allowed||!o.valid)&&o.command!==0)throw Error("stress safety");peak=Math.max(peak,Math.abs(o.command))}stress.push({profile:pr.key,cap_permille:cap,ticks:1000,peak_permille:peak});}}
 check("deterministic stress bounds",stress.length===9);
 // Curves evaluated as normalized math, not active firmware settings.
 const curves={steering:[],accelerator:[]};let e=.35,b=.5;
 for(let n=-1000;n<=1000;n+=100){let x=n/1000;curves.steering.push({input_permille:n,linear_permille:n,experimental_permille:Math.round(1000*Math.sign(x)*((1-e)*Math.abs(x)+e*Math.abs(x)**3))})}
 for(let n=0;n<=1000;n+=100){let x=n/1000;curves.accelerator.push({input_permille:n,linear_command_permille:Math.floor(n*20/100),experimental_command_permille:Math.floor(200*((1-b)*x+b*x*x)+1e-10)})}
 check("steering symmetric bounded monotonic",curves.steering.every((q,i,a)=>q.experimental_permille===-a[a.length-1-i].experimental_permille&&Math.abs(q.experimental_permille)<=1000&&(!i||q.experimental_permille>=a[i-1].experimental_permille)));
 check("accelerator bounded monotonic",curves.accelerator.every((q,i,a)=>q.experimental_command_permille<=q.linear_command_permille&&q.experimental_command_permille>=0&&(!i||q.experimental_command_permille>=a[i-1].experimental_command_permille))&&curves.accelerator.at(-1).experimental_command_permille===200);
 return {schema_version:1,status:"reference_simulation_executed_not_firmware_or_hardware",description:"Replays point 6 synthetic inputs rounded to stored precision, using unchanged model v1. Default profile gain held fixed except gain_reduction (drop to 10 at 800 ms). All profiles cap 50, old SOFT same gain. Equal-gain comparison separately. Stress cap 150 purely hypothetical. Fault model alone; safety integration must latch and revoke allowed. Curves experimental offline only.",columns:["t_ms","command_permille","saturated","limit_permille","valid","stop_requested"],profiles,old_soft:oldSoft,equal_gain:equalGain,stress,curves,checks};
}

export const buildProfiles = (p,old,base) => buildProfilesInternal(model,p,old,base);
