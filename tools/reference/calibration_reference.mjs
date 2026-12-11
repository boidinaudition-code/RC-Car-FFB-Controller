function build(){
 const clamp=(x,a,b)=>Math.max(a,Math.min(b,x));
 const dz=(x,p)=>Math.sign(x)*Math.floor(1000*Math.max(Math.abs(x)-10*p,0)/(1000-10*p));
 function wheel(raw,min,center,max,invert,p){if(!(min<center&&center<max)||p<0||p>5)throw Error("invalid wheel");let d=raw-center,s=d>=0?max-center:center-min;return dz(clamp(Math.trunc(1000*d/s),-1000,1000)*(invert?-1:1),p)||0}
 function pedal(raw,rel,pressed,p){if(rel===pressed||p<0||p>5)throw Error("invalid pedal");return dz(clamp(Math.trunc(1000*(raw-rel)/(pressed-rel)),0,1000),p)||0}
 function servo(x,left,center,right){if(!(Math.min(left,right)<center&&center<Math.max(left,right)))throw Error("invalid servo");return center+Math.trunc((x>=0?left-center:right-center)*Math.abs(x)/1000)}
 function esc(a,neutral,forward,cap,brake){return brake>0?neutral:neutral+Math.trunc((forward-neutral)*Math.min(a,cap*10)/1000)}
 const enc=fields=>fields.flatMap(([n,v])=>Array.from({length:n},(_,i)=>Number((BigInt(v)>>BigInt(i*8))&255n)));
 function crc(b){let c=65535;for(let x of b){c^=x<<8;for(let i=0;i<8;i++)c=((c<<1)^((c&32768)?0x1021:0))&65535}return c}
 const hex=b=>b.map(x=>x.toString(16).padStart(2,"0")).join("");
 let numeric=[],checks=0;
 function add(kind,input,expected,actual){if(actual!==expected)throw Error(kind+JSON.stringify({input,expected,actual}));numeric.push({kind,input,expected});checks++}
 for(let invert of [0,1])for(let raw of [0,490,500,510,750,1000]){let expected=({0:-1000,490:0,500:0,510:0,750:489,1000:1000})[raw]*(invert?-1:1);add("wheel",{raw,min:0,center:500,max:1000,invert,deadzone_pct:2},expected||0,wheel(raw,0,500,1000,invert,2))}
 for(let [raw,expected] of [[0,-1000],[200,-489],[400,0],[700,489],[1000,1000]])add("wheel",{raw,min:0,center:400,max:1000,invert:0,deadzone_pct:2},expected,wheel(raw,0,400,1000,0,2));
 for(let raw of [0,30,31,500,1000]){let exp=({0:0,30:0,31:1,500:484,1000:1000})[raw];add("pedal",{raw,released:0,pressed:1000,deadzone_pct:3},exp,pedal(raw,0,1000,3));add("pedal",{raw:1000-raw,released:1000,pressed:0,deadzone_pct:3},exp,pedal(1000-raw,1000,0,3))}
 add("wheel",{raw:2147483647,min:-2147483648,center:0,max:2147483647,invert:0,deadzone_pct:2},1000,wheel(2147483647,-2147483648,0,2147483647,0,2));
 for(let [x,v] of [[-1000,1300],[-500,1400],[0,1500],[500,1650],[1000,1800]]){add("servo",{x,left:1800,center:1500,right:1300},v,servo(x,1800,1500,1300));add("servo",{x,left:1200,center:1500,right:1700},3000-v,servo(x,1200,1500,1700))}
 for(let [a,cap,b,expected] of [[200,20,0,1600],[200,10,0,1550],[200,0,0,1500],[100,20,1,1500],[0,20,0,1500]])add("esc",{a,neutral:1500,forward:2000,cap,brake:b},expected,esc(a,1500,2000,cap,b));
 const fingerprint=Array.from({length:32},(_,i)=>i), proof=Array(32).fill(0);
 let records=[];
 const payloads=[[1,[...fingerprint,...enc([[2,360],[4,0],[4,500],[4,1000],[1,0],[1,2]])],48],[2,[...fingerprint,...enc([[4,1000],[4,0],[4,0],[4,1000],[1,3],[1,0]])],50],[3,[...fingerprint,...enc([[2,1800],[2,1500],[2,1300],[2,1500],[2,2000],[2,65535],[1,0],[1,20],[2,50]])],48],[4,[...fingerprint,...enc([1,0,0,0,1,0,0,0,1].map(x=>[1,x])),...enc([[4,123],[4,-456],[4,0],[4,10],[4,-20],[4,30],[1,0]])],66],[5,[...fingerprint,...enc([[2,50]]),...proof],66]];
 for(let [kind,p,len] of payloads){if(p.length!==len)throw Error("length");let bytes=[...enc([[2,0x4341],[1,1],[1,kind],[4,1],[2,len],[2,0]]),...p];let full=[...bytes,...enc([[2,crc(bytes)]])];records.push({kind,length:full.length,hex:hex(full),expected_structural_accept:true});let bad=full.slice();bad[15]^=1;records.push({kind,length:bad.length,hex:hex(bad),expected_structural_accept:false,reason:"CRC"});checks+=2}
 const scenarios=[
 ["C01","first boot CONFIG_INVALID only, isolated, USB/CYD healthy","enter passive wheel assistant","FAILSAFE retained, RUN false, FFB zero, capture available"],
 ["C02","ARMED","enter calibration","refuse, no state change"],
 ["C03","passive capture","START held","no ARM, release required"],
 ["C04","wheel step 1","stable window 500 ms with 10 distinct observations","advance only on fresh Enter"],
 ["C05","wheel step 1","500 ms but 9 observations","refuse, stay step"],
 ["C06","wheel step 1","span=1000, noise range=6","refuse; maximum 5"],
 ["C07","wheel step 1","span=1000, noise range=5","accept at fresh Enter"],
 ["C08","wheel extremes","center outside endpoints","reject record"],
 ["C09","wheel extremes","span=1000, half course=199","reject record"],
 ["C10","wheel extremes","halves=300 and 451","reject ratio >1.5"],
 ["C11","wheel return","half min=500, return error=11","refuse, tolerance 10"],
 ["C12","pedal full travel","span=1000, measured travel=599","reject"],
 ["C13","pedal capture accelerator","brake differs from released by 31, span=1000","refuse, tolerance 30"],
 ["C14","passive capture","USB detach or epoch change","abort and discard draft; no ARM"],
 ["C15","passive capture","CYD epoch change","abort draft"],
 ["C16","passive capture","GT or SELECT","abort and stop/disarm priority"],
 ["C17","passive capture","Rond or Triangle","discard draft; preserve compatible previous record"],
 ["C18","passive capture","inactivity exactly 60000 ms","abort, no save"],
 ["C19","passive capture","total exactly 300000 ms","abort, no save"],
 ["C20","confirmation","Enter then NVS failure","no success display, CONFIG_INVALID on critical failure"],
 ["C21","range edit","power loss after durable invalidation marker before HID command","boot blocks ARM"],
 ["C22","range edit","power loss after HID command before new calibration commit","boot blocks ARM"],
 ["C23","range edit","new valid record committed but marker uncleared","boot blocks ARM"],
 ["C24","range edit","record and marker clear verified","calibration valid if identity/range confirmed; no auto ARM"],
 ["C25","record A valid","B CRC invalid","restore A if no marker and identity matches"],
 ["C26","records both valid","same revision different payload","reject ambiguity"],
 ["C27","record valid","hardware fingerprint mismatch","invalidate; no ARM"],
 ["C28","vehicle service passive","remote raw PWM command","reject; no output"],
 ["C29","bench active","lease expires at 250 ms","cancel, neutral/inhibit, no auto restart"],
 ["C30","bench active","cumulative duration exactly 5000 ms","cancel, fresh local confirmation"],
 ["C31","bench active","NC opened","stop priority, cancel lease"],
 ["C32","bench request","motor not physically isolated/confirmation absent","deny"],
 ["C33","IMU calibration","one orientation missing or motion","reject calibration"],
 ["C34","FFB cap record","cap 55 and no approved evidence","reject"],
 ["C35","station passive","Enter held across steps","only first fresh edge accepted"],
 ["C36","passive calibration","new nonrepairable fault","abort and overlay fault"],
 ["C37","vehicle service","ESC active brake without no-reverse qualification","reject, NEUTRAL_ONLY"],
 ["C38","first boot","calibration saved but other safety conditions missing","remain not armable, FFB OFF"]
 ].map(([id,initial,event,expected])=>({id,initial,event,expected}));
 return {schema_version:1,status:"numeric_reference_executed_behavior_oracles_not_executed",description:"All raw ranges, pulse widths, fingerprints and measurements are synthetic test values, never hardware defaults or instructions. CRC vectors structural only; fingerprint/evidence must match actual approved hardware. Behavioral scenarios require native/integration and physical tests.",numeric,records,scenarios,checks};
}

export {build};
