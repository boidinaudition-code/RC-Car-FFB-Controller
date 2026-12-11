function clamp(x,a,b){return Math.max(a,Math.min(b,x))}

function low(y,x,fc,dt){return y+(1-Math.exp(-2*Math.PI*fc*dt))*(x-y)}

function slew(y,x,rate,dt){return y+clamp(x-y,-rate*dt,rate*dt)}

function model(reg,profileId=0){
 const c=reg.ffb_model.station,p=reg.profiles.entries.find(x=>x.id===profileId),coeff=Object.fromEntries(reg.parameters.filter(x=>x.coefficient).map(x=>[x.coefficient,x.coefficient_full_scale_millionths*p[x.key]/1e8]));
 let s=null;
 const zero=(extra={})=>({center:0,damp:0,lateral:0,yaw:0,road:0,gate:0,freshness:0,dynamic:0,raw:0,limit:0,command:0,saturated:false,valid:true,stop_requested:false,...extra});
 function step(i){
 if(!i.allowed){s=null;return zero({stop_requested:true})}
 if(!i.input_valid||!i.imu_valid||![i.t,i.x,i.ax,i.ay,i.az,i.r,i.age,i.imu_age,i.gain,i.cap].every(Number.isFinite)||!Number.isInteger(i.t)||i.t<0||i.t>0xffffffff||!Number.isInteger(i.gain)||i.gain<0||i.gain>100||!Number.isInteger(i.cap)||i.cap<0||i.cap>150||Math.abs(i.x)>1||i.age<0||i.age>=150||i.imu_age<0||i.imu_age>=reg.ffb_model.imu.telemetry_imu_age_max_exclusive_ms){s=null;return zero({valid:false,stop_requested:true})}
 const L=Math.floor(i.cap*i.gain/100),limit=L/1000;
 if(!s){s={t:i.t,x:i.x,v:0,ax:0,ay:0,r:0,azbase:i.az,road:0,on:0,off:0,active:false,g:0,u:0};return zero({limit:L})}
 let dtms=(i.t-s.t)>>>0;
 if(dtms<c.loop_dt_min_ms||dtms>c.loop_dt_max_inclusive_ms){s=null;return zero({valid:false,stop_requested:true,limit:L})}
 let dt=dtms/1000;
 s.v=low(s.v,clamp((i.x-s.x)/dt,-c.normalizers.wheel_velocity_s_inv,c.normalizers.wheel_velocity_s_inv),c.wheel_velocity_lpf_hz,dt);
 s.ax=low(s.ax,i.ax,c.ay_yaw_lpf_hz,dt);s.ay=low(s.ay,i.ay,c.ay_yaw_lpf_hz,dt);s.r=low(s.r,i.r,c.ay_yaw_lpf_hz,dt);
 s.azbase=low(s.azbase,i.az,c.road_highpass_hz,dt);s.road=low(s.road,i.az-s.azbase,c.road_lowpass_hz,dt);
 const age=i.age+i.imu_age,freshness=clamp((c.telemetry_fade_end_ms-age)/(c.telemetry_fade_end_ms-c.telemetry_fade_start_ms),0,1),m=Math.hypot(s.ax,s.ay),a=c.activity;
 if(age<=c.telemetry_fade_start_ms){if(!s.active){s.on=(m>=a.ax_ay_on_m_s2||Math.abs(s.r)>=a.yaw_on_rad_s)?s.on+dtms:0;if(s.on>=a.on_hold_ms){s.active=true;s.off=0}}else{s.off=(m<=a.ax_ay_off_m_s2&&Math.abs(s.r)<=a.yaw_off_rad_s)?s.off+dtms:0;if(s.off>=a.off_hold_ms){s.active=false;s.on=0}}}else{s.active=false;s.on=0;s.off=0}
 s.g=slew(s.g,s.active?1:0,s.active?1/a.attack_s:1/a.release_s,dt);
 const x=i.x,center=-coeff.Kc*x*(c.center_linear_fraction+(1-c.center_linear_fraction)*Math.abs(x))*(c.center_idle_scale+(1-c.center_idle_scale)*s.g*freshness),damp=-coeff.Kd*clamp(s.v/c.normalizers.wheel_velocity_s_inv,-1,1);
 const lateral=-coeff.Ka*clamp(s.ay/c.normalizers.ay_m_s2,-1,1),yaw=-coeff.Kr*clamp(s.r/c.normalizers.yaw_rad_s,-1,1),road=clamp(coeff.Kb*clamp(s.road/c.normalizers.road_m_s2,-1,1),-limit*c.road_limit_fraction,limit*c.road_limit_fraction);
 let dynamic=clamp(s.g*freshness*(lateral+yaw+road),-limit*c.dynamic_limit_fraction,limit*c.dynamic_limit_fraction);
 if(dynamic*s.v>0)dynamic*=1-clamp((Math.abs(s.v)-c.assist_guard_velocity_start_s_inv)/(c.assist_guard_velocity_end_s_inv-c.assist_guard_velocity_start_s_inv),0,1);
 const raw=center+damp+dynamic,target=clamp(raw,-limit,limit);
 let prev=clamp(s.u,-limit,limit);if(prev*target<=0)prev=0;else if(Math.abs(prev)>Math.abs(target))prev=target;
 s.u=clamp(slew(prev,target,c.output_slew_per_s,dt),-limit,limit);
 const command=clamp(Math.trunc(s.u*1000),-L,L);s.t=i.t;s.x=i.x;
 return zero({center,damp,lateral,yaw,road,gate:s.g,freshness,dynamic,raw,limit:L,command,saturated:Math.abs(raw)>limit});
 }
 return {step,reset:()=>{s=null}}
}

function biquad(fs,fc,q){let w=2*Math.PI*fc/fs,co=Math.cos(w),al=Math.sin(w)/(2*q),a0=1+al;return {b0:(1-co)/2/a0,b1:(1-co)/a0,b2:(1-co)/2/a0,a1:-2*co/a0,a2:(1-al)/a0}}

function cascade(fs,fc,qs){const sections=qs.map(q=>({c:biquad(fs,fc,q),z1:0,z2:0}));return {step(x){for(let s of sections){let y=s.c.b0*x+s.z1;s.z1=s.c.b1*x-s.c.a1*y+s.z2;s.z2=s.c.b2*x-s.c.a2*y;x=y}return x}}}

function attenuation(reg,f){let c=reg.ffb_model.imu,fs=c.nominal_odr_hz,filter=cascade(fs,c.anti_alias_cutoff_hz,c.anti_alias_q),sumIn=0,sumOut=0;for(let n=0;n<fs*8;n++){let x=Math.sin(2*Math.PI*f*n/fs),y=filter.step(x);if(n>=fs*4){sumIn+=x*x;sumOut+=y*y}}return 10*Math.log10(sumOut/sumIn)}

function build(reg){
 const round=x=>Math.round(x*1e8)/1e8;
 const specs=[
 ["idle",2200,t=>({})],["wheel_step_left",2200,t=>({x:t>=300&&t<1300?.45:0})],["wheel_step_right",2200,t=>({x:t>=300&&t<1300?-.45:0})],
 ["left_turn",2400,t=>({x:t>=500&&t<1600?.25:0,ay:t>=500&&t<1600?2.2:0,r:t>=500&&t<1600?.9:0})],
 ["right_turn",2400,t=>({x:t>=500&&t<1600?-.25:0,ay:t>=500&&t<1600?-2.2:0,r:t>=500&&t<1600?-.9:0})],
 ["road_moving",2400,t=>({ax:t>=300&&t<1800?.9:0,az:t>=700&&t<1500?4*Math.sin(2*Math.PI*8*t/1000):0})],
 ["static_knock",1600,t=>({az:t>=500&&t<560?8:0})],["braking",2000,t=>({ax:t>=500&&t<1200?-2.5:0})],
 ["telemetry_aging",1800,t=>({ay:2.2,r:.9,age:t<1000?0:t-1000})],["gain_reduction",1600,t=>({x:.9,gain:t<800?100:10})],
 ["stop",1500,t=>({x:.8,allowed:t<800})],["imu_invalid",1500,t=>({x:.8,imu_valid:t<800})],
 ["rapid_steering",2200,t=>({x:.5*Math.sin(2*Math.PI*3*t/1000),ay:2,r:.8})],["clock_gap",1400,t=>({x:.4,t:t>=800?t+50:t})]
 ];
 let cases=[];
 for(let [name,duration,fn] of specs){let m=model(reg),rows=[];for(let t=0;t<=duration;t+=10){const i={t,x:0,ax:0,ay:0,az:0,r:0,age:0,imu_age:4,gain:30,cap:50,allowed:true,input_valid:true,imu_valid:true,...fn(t)},o=m.step(i);if(Math.abs(o.command)>o.limit||((!o.valid||!i.allowed)&&o.command!==0))throw Error(name+" bound");rows.push([i.t,round(i.x),round(i.ax),round(i.ay),round(i.az),round(i.r),i.age,i.imu_age,i.gain,i.cap,Number(i.allowed),Number(i.input_valid),Number(i.imu_valid),round(o.center),round(o.damp),round(o.lateral),round(o.yaw),round(o.road),round(o.gate),round(o.freshness),round(o.dynamic),round(o.raw),o.limit,o.command,Number(o.valid),Number(o.stop_requested),Number(o.saturated)])}cases.push({name,rows})}
 let lookup=Object.fromEntries(cases.map(x=>[x.name,x.rows]));
 function check(name,condition){if(!condition)throw Error(name);return name}
 let checks=[check("idle zero",lookup.idle.every(r=>r[23]===0)),check("left right mirror",lookup.left_turn.every((r,i)=>r[23]===-lookup.right_turn[i][23])),check("wheel mirror",lookup.wheel_step_left.every((r,i)=>r[23]===-lookup.wheel_step_right[i][23])),check("static knock no dynamics",lookup.static_knock.every(r=>r[20]===0)),check("road motion produces signal",lookup.road_moving.some(r=>r[23]!==0)),check("braking gate but no lateral force",lookup.braking.every(r=>r[23]===0)),check("stop zero same tick",lookup.stop.find(r=>r[0]===800)[23]===0),check("gain reduction immediate",Math.abs(lookup.gain_reduction.find(r=>r[0]===800)[23])<=5),check("aging hard stop",lookup.telemetry_aging.find(r=>r[0]===1150)[24]===0),check("aging dynamic zero by 100",lookup.telemetry_aging.find(r=>r[0]===1100)[20]===0),check("invalid IMU zero",lookup.imu_invalid.find(r=>r[0]===800)[23]===0&&lookup.imu_invalid.find(r=>r[0]===800)[24]===0),check("gap invalid",lookup.clock_gap.find(r=>r[0]===850)[24]===0)];
 let frequency=[2,5,8,12,20,25,40,60,90].map(f=>({hz:f,db:round(attenuation(reg,f))}));
 checks.push(check("anti alias at 25Hz <= -25dB",frequency.find(x=>x.hz===25).db<=-25),check("cutoff around -3dB",Math.abs(frequency.find(x=>x.hz===12).db+3.01)<.03));
 // Isolated edge cases; safety state machine must latch stop and revoke allowed before next step.
 let m=model(reg),base={t:0,x:0,ax:0,ay:0,az:0,r:0,age:0,imu_age:4,gain:30,cap:50,allowed:true,input_valid:true,imu_valid:true};
 m.step({...base,t:0xfffffff8});checks.push(check("clock wrap valid",m.step({...base,t:2}).valid));
 m.reset();m.step(base);checks.push(check("NaN invalid",!m.step({...base,t:10,ay:NaN}).valid));
 m.reset();m.step(base);checks.push(check("zero dt invalid",!m.step(base).valid));
 m.reset();m.step(base);checks.push(check("imu age boundary",!m.step({...base,t:10,imu_age:30}).valid));
 return {schema_version:1,model_version:1,status:"reference_simulation_executed_not_firmware_or_hardware",description:"Station inputs are synthetic gravity-compensated/anti-aliased, held at 100 Hz for deterministic model checks; not vehicle dynamics. Freshness independently injected. Floating outputs rounded; integer tolerance 1 milli for floating edge, safety bounds/zero exact. Fault cases intentionally test model alone; safety integration must revoke allowed and latch faults until new ARM.",columns:["t_ms","wheel_x","ax_m_s2","ay_m_s2","az_m_s2","yaw_rad_s","rx_age_ms","imu_age_ms","gain_pct","cap_permille","allowed","input_valid","imu_valid","center","damp","lateral","yaw","road","gate","freshness","dynamic","raw","limit_permille","command_permille","valid","stop_requested","saturated"],cases,frequency_response:frequency,checks};
}

export {model,biquad,cascade,attenuation,build};
