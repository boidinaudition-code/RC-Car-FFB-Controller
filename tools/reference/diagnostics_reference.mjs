function parse(line){
 if(typeof line!=="string"||!line.endsWith("\n"))return {ok:false,code:"BAD_SYNTAX"};
 let raw=line.slice(0,-1);if(raw.length>128)return {ok:false,code:"BAD_LENGTH"};if(raw.endsWith("\r"))raw=raw.slice(0,-1);
 if(raw==="STOP")return {ok:true,cmd:"STOP",id:null,args:[]};
 if(!/^[\x20-\x7e]+$/.test(raw)||raw.startsWith(" ")||raw.endsWith(" ")||raw.includes("  "))return {ok:false,code:"BAD_SYNTAX"};
 const t=raw.split(" "),id=t.shift();const uint=x=>/^[1-9][0-9]{0,9}$/.test(x??"")&&Number(x)<=4294967295;
 if(!uint(id))return {ok:false,code:"BAD_ARG"};
 const exact=["help","version","status","health","service enter isolated","service exit","config check","usb describe","usb axes","ffb status","imu status","pwm status","radio status","ui status","bench cancel"];
 let full=t.join(" "),cmd=full,args=[];
 if(!exact.includes(full)){
  if(t[0]==="capture"){if(t.length!==3||!["usb","imu","radio","ui","pwm"].includes(t[1])||!uint(t[2])||Number(t[2])>10)return {ok:false,code:"BAD_ARG"};cmd="capture";args=t.slice(1)}
  else if(t[0]==="ui"&&t[1]==="pattern"){if(t.length!==3||!["red","green","blue","white","black","grid"].includes(t[2]))return {ok:false,code:"BAD_ARG"};cmd="ui pattern";args=t.slice(2)}
  else if(t[0]==="bench"&&t[1]==="prepare"){let presets={ffb:["positive","negative","zero"],servo:["center","left","right"],esc:["neutral","forward_signal"]};if(t.length!==4||!presets[t[2]]?.includes(t[3]))return {ok:false,code:"BAD_ARG"};cmd="bench prepare";args=t.slice(2)}
  else if(t[0]==="bench"&&["confirm","hold"].includes(t[1])){if(t.length!==(t[1]==="hold"?4:3)||!/^[0-9a-f]{32}$/.test(t[2]??"")||/^0+$/.test(t[2])||(t[1]==="hold"&&!uint(t[3])))return {ok:false,code:"BAD_ARG"};cmd="bench "+t[1];args=t.slice(2)}
  else return {ok:false,code:"UNKNOWN_CMD"};
 }
 return {ok:true,id:Number(id),cmd,args};
}

function authorize(p,node,mode,healthy,isolated,qualified){
 if(!p.ok)return p.code;
 if(p.cmd==="STOP")return "OK";
 let owner={"usb describe":["station"],"usb axes":["station"],"ffb status":["station"],"imu status":["car"],"pwm status":["car"],"radio status":["station","car"],"ui status":["station","cyd"],"config check":["station","car"],"ui pattern":["cyd"],"bench cancel":["station","car"],"bench confirm":["station","car"],"bench hold":["station","car"],"bench prepare":p.args[0]==="ffb"?["station"]:["car"],capture:{usb:["station"],imu:["car"],radio:["station","car"],ui:["station","cyd"],pwm:["car"]}[p.args[0]]};
 if(owner[p.cmd]&&!owner[p.cmd].includes(node))return "WRONG_NODE";
 if(["help","version","status","health","ffb status","imu status","pwm status","radio status","ui status","bench cancel"].includes(p.cmd))return "OK";
 if(p.cmd==="service enter isolated")return mode!=="SAFE"?"WRONG_STATE":!isolated?"NOT_ISOLATED":!healthy?"NOT_HEALTHY":"OK";
 if(mode!=="SERVICE")return "WRONG_STATE";
 if(p.cmd==="service exit")return "OK";
 if(!isolated)return "NOT_ISOLATED";
 if(!healthy)return "NOT_HEALTHY";
 if(p.cmd.startsWith("bench ")&&!qualified)return "NOT_QUALIFIED";
 return "OK";
}

function lease(events){
 let phase="IDLE",prepared=0,confirmed=0,start=null,last=null,next=1,token=null;let out=[];
 const cancel=()=>{phase="IDLE";token=null;start=null;last=null;next=1};
 for(let e of events){let t=e.t,code="OK";
  if((phase==="PREPARED"&&t-prepared>=10000)||(phase==="CONFIRMED"&&t-confirmed>=250)||(phase==="ACTIVE"&&(t-last>=250||t-start>=5000))){cancel();code="EXPIRED"}
  if(e.kind==="stop"||e.kind==="fault"||e.kind==="release"||e.kind==="reset"){cancel()}
  else if(e.kind==="prepare"){if(phase!=="IDLE")code="BUSY";else if(!e.qualified||!e.isolated)code="NOT_QUALIFIED";else {phase="PREPARED";prepared=t;token=e.token;next=1}}
  else if(e.kind==="confirm"){if(phase!=="PREPARED"||token!==e.token){cancel();if(code!=="EXPIRED")code="BAD_TOKEN"}else{phase="CONFIRMED";confirmed=t}}
  else if(e.kind==="hold"){if(!["CONFIRMED","ACTIVE"].includes(phase)||token!==e.token){cancel();if(code!=="EXPIRED")code="BAD_TOKEN"}else if(e.seq!==next){cancel();code="BAD_SEQ"}else if(!e.held||!e.healthy){cancel();code="NOT_HEALTHY"}else{if(start===null)start=t;phase="ACTIVE";last=t;next++}}
  out.push({t,phase,output_allowed:phase==="ACTIVE",code});
 }
 return out;
}

function build(){
 const T="1234567890abcdef1234567890abcdef",U="abcdef1234567890abcdef1234567890";
 const tests=[
 ["1 help\n",true],["4294967295 status\r\n",true],["STOP\n",true],["STOP\r\n",true],["2 capture imu 10\n",true],["3 ui pattern grid\n",true],["4 bench prepare esc forward_signal\n",true],[`5 bench confirm ${T}\n`,true],[`6 bench hold ${T} 1\n`,true],["1 bench cancel\n",true],["1 service enter isolated\n",true],["1 config check\n",true],
 ["0 status\n",false],["01 status\n",false],["4294967296 status\n",false],["1  status\n",false],["1 status \n",false],["1\tstatus\n",false],["1 status",false],["1 status\r\r\n",false],["STOP extra\n",false],["stop\n",false],["1 set_pwm 1500\n",false],["1 arm\n",false],["1 capture imu 11\n",false],["1 capture imu 0\n",false],["1 capture raw 1\n",false],["1 ui pattern off\n",false],["1 bench prepare servo 1500\n",false],[`1 bench hold ${T} 0\n`,false],[`1 bench confirm ${"0".repeat(32)}\n`,false],[`1 bench hold ${T.toUpperCase()} 1\n`,false],["1 "+"a".repeat(127)+"\n",false],["1 status; arm\n",false],["1 dump keys\n",false],["1 status\u0000\n",false]];
 let parser=tests.map(([line,expected])=>{let actual=parse(line);if(actual.ok!==expected)throw Error(line);return {line,expected_ok:expected,actual}});
 let gateSpecs=[
 ["1 status\n","station","ARMED",true,false,false,"OK"],["1 capture usb 1\n","station","ARMED",true,true,true,"WRONG_STATE"],["1 bench prepare ffb positive\n","station","SERVICE",true,true,false,"NOT_QUALIFIED"],["1 bench prepare servo left\n","station","SERVICE",true,true,true,"WRONG_NODE"],["1 bench prepare ffb positive\n","station","SERVICE",true,true,true,"OK"],["1 bench prepare esc forward_signal\n","car","SERVICE",true,false,true,"NOT_ISOLATED"],["1 service enter isolated\n","car","SAFE",true,false,true,"NOT_ISOLATED"],["1 service enter isolated\n","car","SAFE",true,true,true,"OK"],["1 service enter isolated\n","car","ARM_PENDING",true,true,true,"WRONG_STATE"],["1 ui pattern red\n","cyd","SERVICE",true,true,false,"OK"],["1 ui pattern red\n","station","SERVICE",true,true,false,"WRONG_NODE"],["1 usb describe\n","car","SERVICE",true,true,true,"WRONG_NODE"],["1 config check\n","station","SERVICE",false,true,true,"NOT_HEALTHY"],["STOP\n","car","ARMED",false,false,false,"OK"],["1 bench cancel\n","car","ARMED",false,false,false,"OK"]];
 let gates=gateSpecs.map(([line,node,mode,healthy,isolated,qualified,expected])=>{let actual=authorize(parse(line),node,mode,healthy,isolated,qualified);if(actual!==expected)throw Error("gate "+line);return {line,node,mode,healthy,isolated,qualified,expected,actual}});
 let prep={t:0,kind:"prepare",token:T,qualified:true,isolated:true},confirm={t:10,kind:"confirm",token:T},hold=(t,seq=1,token=T)=>({t,kind:"hold",token,seq,held:true,healthy:true});
 let ls=[
 ["prepare_no_output",[prep],[false]],["confirm_no_output",[prep,confirm],[false,false]],["first_hold",[prep,confirm,hold(20)],[false,false,true]],["first_hold_deadline",[prep,confirm,hold(260)],[false,false,false]],["renew_deadline",[prep,confirm,hold(20),hold(270,2)],[false,false,true,false]],["renew_before_deadline",[prep,confirm,hold(20),hold(269,2)],[false,false,true,true]],["duplicate_seq",[prep,confirm,hold(20),hold(100,1)],[false,false,true,false]],["skipped_seq",[prep,confirm,hold(20),hold(100,3)],[false,false,true,false]],["wrong_token",[prep,confirm,hold(20),hold(100,2,U)],[false,false,true,false]],["stop",[prep,confirm,hold(20),{t:30,kind:"stop"},hold(40,2)],[false,false,true,false,false]],["release",[prep,confirm,hold(20),{t:30,kind:"release"}],[false,false,true,false]],["fault",[prep,confirm,hold(20),{t:30,kind:"fault"}],[false,false,true,false]],["reset",[prep,confirm,hold(20),{t:30,kind:"reset"}],[false,false,true,false]],["prepare_expired",[prep,{...confirm,t:10000}],[false,false]],["total_expired",[prep,confirm,...Array.from({length:51},(_,i)=>hold(20+100*i,i+1))],[false,false,...Array(50).fill(true),false]]];
 let leases=ls.map(([name,events,expected])=>{let actual=lease(events);if(JSON.stringify(actual.map(x=>x.output_allowed))!==JSON.stringify(expected))throw Error(name);return {name,events,expected_output_allowed:expected,actual}});
 let behavioral=["fragmented CRLF","overflow then discard to LF, next STOP accepted","partial line timeout inclusive","STOP with normal queue full","no raw input echoed on error","logs saturated, safety unchanged","serial unplug with no detectable event, lease expiry","physical isolation lost, cancel immediately","qualified local bench hold release, cancel","NC opens at same tick as hold, stop wins","reboot never restores lease","no bench access by radio/UART inter-cartes","CYD pattern invalidates rendered status","capture ends at duration and on STOP","no capture while armed","no secrets in logs","unknown telemetry exported null","no physical stop confirmation from PWM or response"].map((description,i)=>({id:"D"+(i+1),description,status:"specified_not_executed"}));
 const base={schema:1,kind:"log",node:"station",boot_id:"0000000000000001",local_ms:100,seq:1,provenance:"synthetic"};
 const logs=[{...base,event:"state",data:{local_state:1,remote_state:null,fault_mask:0,reason:0,mode:"EXPLOITATION",run_allowed:false,ffb_allowed:false}},{...base,node:"car",seq:2,event:"pwm",data:{run_allowed:false,steering_pwm_us:null,esc_pwm_us:null,nc_clear:true,local_cap_pct:null,source:"inhibited"}},{...base,kind:"response",seq:3,event:"response",req_id:1,status:"OK",code:"OK",data:{run_allowed:false}}];
 for(let l of logs)if(JSON.stringify(l).length+1>1024||JSON.parse(JSON.stringify(l)).schema!==1)throw Error("log sample");
 return {schema:1,status:"reference_executed_not_firmware",description:"Pure line parser, abstract authorization and lease transition reference, not streaming parser or safety module. Tokens synthetic fixtures only. Does not verify physical isolation, concurrency, actual driver or release detection. Behavioral oracles remain unexecuted.",parser,gates,leases,behavioral,logs};
}

export {parse,authorize,lease,build};
