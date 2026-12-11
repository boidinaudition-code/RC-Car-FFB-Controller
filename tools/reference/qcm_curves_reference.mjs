// Candidate QCM v4 — offline math only, no access to hardware.
import assert from 'node:assert/strict';
const steer=(x,e)=>Math.trunc(((100-e)*x*1000000+e*x*x*x)/100000000)||0;
const accel=(p,b,c)=>Math.floor(((100-b)*p*1000+b*p*p)*c/10000000);
const car=(p,b,c,local)=>Math.min(accel(p,b,c),local*10);
let steeringPoints=0, acceleratorPoints=0, doubleCapPoints=0;
for(let e=0;e<=70;e+=5){let prev=-1001;for(let x=-1000;x<=1000;x++){let y=steer(x,e);assert(y>=prev&&Math.abs(y)<=Math.abs(x));assert.equal(y,-steer(-x,e)||0);if(e===0)assert.equal(y,x||0);prev=y;steeringPoints++;}assert.equal(steer(-1000,e),-1000);assert.equal(steer(1000,e),1000);assert.equal(steer(0,e),0);}
for(let b=0;b<=100;b+=5)for(let c=0;c<=20;c+=5){let prev=-1;for(let p=0;p<=1000;p++){let y=accel(p,b,c);assert(y>=prev&&y>=0&&y<=Math.floor(p*c/100));if(b===0)assert.equal(y,Math.floor(p*c/100));prev=y;acceleratorPoints++;for(let local=0;local<=20;local++){let z=car(p,b,c,local);assert(z>=0&&z<=y&&z<=local*10&&z<=200);doubleCapPoints++;}}assert.equal(accel(0,b,c),0);assert.equal(accel(1000,b,c),c*10);}
assert.equal(steer(500,35),368);assert.equal(accel(500,50,20),75);
const samples=[0,250,500,750,1000].map(x=>({input_permille:x,steering_linear:steer(x,0),steering_expo35:steer(x,35),accel_linear_cap20:accel(x,0,20),accel_progress50_cap20:accel(x,50,20)}));
console.log(JSON.stringify({status:'candidate_curves_math_only',node:process.version,steeringPoints,acceleratorPoints,doubleCapPoints,samples},null,2));
