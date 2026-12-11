function norm(v){return Math.hypot(...v)}

function normalize(v){let n=norm(v);if(!Number.isFinite(n)||n<1e-9)throw Error("invalid vector");return v.map(x=>x/n)}

function cross(a,b){return [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]]}

function gravityStep(n,f,omega,dt,c){
 if(![...n,...f,...omega,dt].every(Number.isFinite)||dt<=0||dt>=c.sample_interval_max_exclusive_ms/1000)throw Error("invalid sample");
 let d=cross(omega,n),pred=normalize(n.map((x,i)=>x-dt*d[i])),res=f.map((x,i)=>x-c.gravity_m_s2*pred[i]);
 let corrected=Math.abs(norm(f)-c.gravity_m_s2)<=c.attitude_correction_accel_norm_tolerance_m_s2&&norm(omega)<=c.attitude_correction_gyro_norm_max_rad_s&&norm(res)<=c.attitude_correction_residual_max_m_s2;
 let out=pred;
 if(corrected){let a=1-Math.exp(-dt/c.attitude_tau_s),fhat=normalize(f);out=normalize(pred.map((x,i)=>(1-a)*x+a*fhat[i]))}
 return {n:out,a:f.map((x,i)=>x-c.gravity_m_s2*out[i]),corrected};
}

function imuChecks(reg){
 let c=reg.ffb_model.imu,g=c.gravity_m_s2,dt=1/c.nominal_odr_hz,results=[];
 const check=(name,condition,data={})=>{if(!condition)throw Error(name);results.push({name,pass:true,...data})};
 for(let i=0;i<3;i++)for(let sign of [-1,1]){let n=[0,0,0];n[i]=sign;let o=gravityStep(n,n.map(x=>x*g),[0,0,0],dt,c);check("stationary_axis_"+i+"_"+sign,norm(o.a)<1e-10,{residual_m_s2:norm(o.a)})}
 let o=gravityStep([0,0,1],[2,0,g],[0,0,0],dt,c);check("longitudinal_acceleration_not_gravity",!o.corrected&&Math.abs(o.a[0]-2)<1e-10,{residual:o.a});
 o=gravityStep([0,0,1],[0,2,g],[0,0,0],dt,c);check("lateral_acceleration_not_gravity",!o.corrected&&Math.abs(o.a[1]-2)<1e-10,{residual:o.a});
 let n=[0,0,1],w=0.6,maxError=0;
 for(let k=1;k<=c.nominal_odr_hz*2;k++){let th=w*k*dt,truth=[0,Math.sin(th),Math.cos(th)];let o=gravityStep(n,truth.map(x=>x*g),[w,0,0],dt,c);n=o.n;maxError=Math.max(maxError,norm(o.a))}
 check("pure_roll_gyro_sign",maxError<0.001,{max_residual_m_s2:maxError});
 let rejected=false;try{gravityStep([0,0,1],[NaN,0,g],[0,0,0],dt,c)}catch(e){rejected=true}check("nonfinite_rejected",rejected);
 rejected=false;try{gravityStep([0,0,1],[0,0,g],[0,0,0],.015,c)}catch(e){rejected=true}check("sample_gap_rejected",rejected);
 return results;
}

export {gravityStep,imuChecks};
