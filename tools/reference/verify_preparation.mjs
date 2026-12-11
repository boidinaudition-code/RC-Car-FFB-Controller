// Offline preparation check, not firmware/CI or hardware validation.
// Run from repository root: node tools/reference/verify_preparation.mjs
import fs from 'node:fs';
import { build as buildFfb, model } from './ffb_reference.mjs';
import { imuChecks } from './imu_reference.mjs';
import { buildProfiles } from './profiles_reference.mjs';
import { build as buildCalibration } from './calibration_reference.mjs';
import { buildSystem } from './system_reference.mjs';
import { build as buildDiagnostics } from './diagnostics_reference.mjs';
const read=p=>fs.readFileSync(p,'utf8');
const json=p=>JSON.parse(read(p));
const eq=(a,b)=>JSON.stringify(a)===JSON.stringify(b);
const checks=[];
function check(name,condition){checks.push({name,pass:!!condition});}
const manifest=json('docs/dev-tasks.json'),dispatch=json('docs/dispatch-plan.json'),rd=read('docs/ROADMAP.md');
const tasks=manifest.tasks,ids=tasks.map(t=>t.id),refs=[...new Set(dispatch.tasks.flatMap(t=>t.read_first))];
check('24_unique_task_ids',ids.length===24&&new Set(ids).size===24&&ids.every((x,i)=>x==='DEV-'+String(i+1).padStart(2,'0')));
check('dispatch_exact_ids',eq(ids,dispatch.tasks.map(t=>t.id)));
check('references_exist',refs.every(p=>fs.existsSync(p)));
check('dependencies_known_and_unique',tasks.every(t=>t.depends_on.every(x=>ids.includes(x)&&x!==t.id)&&new Set(t.depends_on).size===t.depends_on.length));
function topological(ts){let seen=new Set(),waves=[];while(seen.size<ts.length){let w=ts.filter(t=>!seen.has(t.id)&&t.depends_on.every(x=>seen.has(x))).map(t=>t.id);if(!w.length)break;waves.push(w);w.forEach(x=>seen.add(x))}return {seen:seen.size,waves}}
let graph=topological(tasks);check('acyclic',graph.seen===24);check('approved_graph',tasks.reduce((n,t)=>n+t.depends_on.length,0)===49&&graph.waves.length===10&&Math.max(...graph.waves.map(w=>w.length))===8&&[['DEV-04','DEV-08'],['DEV-14','DEV-13'],['DEV-04','DEV-17']].every(([p,c])=>tasks.find(t=>t.id===c).depends_on.includes(p)));
check('human_gates',eq(tasks.filter(t=>t.human_gate).map(t=>t.id),['DEV-08','DEV-21','DEV-23']));
const differences=[];
for(const t of tasks){let section=rd.split(new RegExp('^### '+t.id+' — ','m'))[1]?.split(/^### DEV-|^## /m)[0]??'';for(const [field,label] of [['goal','But et travail'],['deliverables','Livrables'],['acceptance','Acceptation']]){let value=section.split('\n').find(x=>x.startsWith('**'+label+' :** '))?.split(':** ')[1];if(value?.replace(/\.$/,'')!==t[field]?.replace(/\.$/,''))differences.push([t.id,field])}}
check('roadmap_manifest_equal',differences.length===0);
const old=json('tests/fixtures/ffb/reference-config-v1.json'),ff=json('tests/fixtures/ffb/model-v1.json'),imu=json('tests/fixtures/ffb/imu-gravity-v1.json'),p=json('tests/fixtures/profiles/reference-config-v1.json'),s=json('tests/fixtures/system/reference-config-v1.json');
check('ffb_exact',eq(buildFfb(old),ff));check('imu_exact',eq(imuChecks(old),imu.checks));check('profiles_exact',eq(buildProfiles(p,old,ff),json('tests/fixtures/profiles/comparison-v1.json')));check('calibration_exact',eq(buildCalibration(),json('tests/fixtures/calibration/v1.json')));check('system_exact',eq(buildSystem(s),json('tests/fixtures/system/v1.json')));check('diagnostics_exact',eq(buildDiagnostics(),json('tests/fixtures/diagnostics/v1.json')));
const params=json('config/parameters.json'),oracles=json('tests/fixtures/parameters/scenarios-v1.json'),map=new Map(params.parameters.map(x=>[x.id,x]));
check('parameter_ids',params.parameters.length===14&&map.size===14&&params.parameters.every((x,i)=>x.id===i+1));
check('profile_defaults_match',params.parameters.filter(x=>x.scope==='profile').every(x=>x.default===params.profiles.entries[0][x.key]));
let numeric=0,bad=[];
for(const x of oracles.cases){let i=x.input,o=x.expected,ok=true;if(x.kind==='ffb_limit'){numeric++;ok=Math.floor(i.cap_permille*i.gain_pct/100)===o.limit_permille}else if(x.kind==='coefficient'){numeric++;ok=map.get(i.id).coefficient_full_scale_millionths*i.pct/100===o.coefficient_millionths}else if(x.kind==='acceleration'){numeric++;let p=i.pedal_permille,b=i.accel_progress_pct,c=i.station_limit_pct;let a=Math.floor(((100-b)*p*1000+b*p*p)*c/10000000);ok=a===o.station_permille&&Math.min(a,i.local_cap_pct*10)===o.car_max_permille}else if(x.kind==='steering'){numeric++;let x0=i.steering_permille,e=i.steering_expo_pct;ok=(Math.trunc(((100-e)*x0*1000000+e*x0*x0*x0)/100000000)||0)===o.steering_permille}else if(x.kind==='validate'){numeric++;let q=map.get(i.id),a=!!q&&(q.allowed?q.allowed.includes(i.value):Number.isInteger(i.value)&&i.value>=q.min&&i.value<=q.max&&(i.value-q.min)%q.step===0);ok=a===o.accepted}if(!ok)bad.push(x.id)}
check('parameter_numeric',numeric===89&&bad.length===0);
const crc=b=>{let c=65535;for(let x of b){let a=((c>>8)^x)&255;a^=a>>4;c=((c<<8)^(a<<12)^(a<<5)^a)&65535;}return c};
const unhex=s=>s.match(/../g).map(x=>parseInt(x,16));
let wireBad=[],valid=json('tests/fixtures/contracts/v4.json').cases.filter(x=>x.expected_codec_accept);
for(let x of valid){let b=unhex(x.decoded_hex),off=x.link==='radio'?30:24;if(b.length!==x.length||b[off]+256*b[off+1]+off+4!==b.length||crc(b.slice(0,-2))!==(b.at(-2)+256*b.at(-1)))wireBad.push(x.name);if(x.framed_hex){let a=unhex(x.framed_hex),out=[];if(a.pop()!==0)wireBad.push(x.name+' delimiter');for(let i=0;i<a.length;){let n=a[i++];if(n<1||i+n-1>a.length){wireBad.push(x.name+' cobs');break}out.push(...a.slice(i,i+n-1));i+=n-1;if(n<255&&i<a.length)out.push(0)}if(!eq(out,b))wireBad.push(x.name+' cobs decoded')}}
check('wire_valid_crc_size_cobs',valid.length===17&&wireBad.length===0&&valid.every(x=>unhex(x.decoded_hex)[2]===4));
check('contract_v4',params.contract_version===4&&!Object.hasOwn(params.immutable_safety,'deadman_required')&&json('tests/fixtures/contracts/v4.json').contract_version===4);
check('wire_reserved_bits_clear',valid.every(x=>{let b=unhex(x.decoded_hex);return !(x.link==='radio'&&b[3]===16&&(b[38]&1))&&!(x.link==='radio'&&b[3]===17&&(b[51]&4))&&!(x.link==='uart'&&b[3]===2&&((b[59]&128)||(b[28]&4)||(b[32]&4)||b[36]===2));}));
check('v4_defaults_and_policy',params.parameters[9].default===270&&map.get(11).key==='ffb_preference'&&map.get(11).persistence==='station_nvs'&&map.get(13).default===35&&map.get(14).default===50&&params.runtime_rules.degraded_cyd.ffb_allowed===false&&params.immutable_safety.reverse_allowed===false&&params.immutable_safety.auto_rearm===false);
let result={status:'preparation_checks_only',checks,tickets:tasks.length,edges:tasks.reduce((n,t)=>n+t.depends_on.length,0),waves:graph.waves,document_refs:refs.length,parameter_numeric:numeric,wire_valid:valid.length,differences,bad,wireBad,limitations:'No ESP-IDF build, C++ native tests, CI execution, Hermes board or hardware validation.'};
console.log(JSON.stringify(result,null,2));if(checks.some(x=>!x.pass))process.exitCode=1;
