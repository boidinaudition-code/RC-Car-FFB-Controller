import {createHash} from 'node:crypto';
// Preparation checks only: no firmware, hardware or production session implementation.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
const json=p=>JSON.parse(fs.readFileSync(p,'utf8'));
const registry=json('config/parameters.json'), params=new Map(registry.parameters.map(p=>[p.id,p]));
const scenarios=json('tests/fixtures/parameters/scenarios-v1.json').cases;
const numeric=new Set(['validate','ffb_limit','coefficient','acceleration','steering']);
const grid=(q,v)=>q.allowed?q.allowed.includes(v):Number.isInteger(v)&&v>=q.min&&v<=q.max&&(v-q.min)%q.step===0;
const clamp=(v,l,h)=>Math.max(l,Math.min(v,h));
function evaluate(c){
 const i=c.input,q=params.get(i.id);
 switch(c.kind){
 case 'rotary':return {value:q.allowed?q.allowed[clamp(q.allowed.indexOf(i.value)+i.delta,0,q.allowed.length-1)]:clamp(i.value+i.delta*q.step,q.min,q.max),nvs_writes:0};
 case 'edit':{
  let accepted=grid(q,i.candidate)&&i.state==='DISARMED';
  if(i.state==='ARMED')accepted=i.id===1&&grid(q,i.candidate)&&(i.candidate<=i.previous||i.live_gain_qualified===true);
  if(i.id===12)accepted=accepted&&i.source==='service'&&i.validated_cap===true;
  if(i.id===10)accepted=accepted&&i.driver_range_supported===true;
  if(i.id===11)accepted=accepted&&i.explicit_confirmation===true&&i.healthy===true;
  const active=accepted&&i.commit!==false?i.candidate:i.previous;
  return {accepted,active,reason:accepted?null:'NOT_DISARMED',dirty:accepted&&i.state==='ARMED',nvs_writes:0,limit_permille:Math.floor(50*active/100),ffb_preference:accepted&&i.id===11?i.candidate:undefined,output_permille:0,run_allowed:false,commit_requested:accepted&&i.commit!==false};
 }
 case 'ffb_output':return i.square_pressed?{output_permille:0,locked:true,nvs_writes:0,ffb_preference:0}:{abs_output_max_permille:Math.min(Math.abs(i.prior_output_permille),Math.floor(i.cap_permille*i.gain_pct/100)),immediate:true};
 case 'boot':return {run_allowed:false,output_permille:0,ffb_authorized:false,config_valid:i.valid_critical_record!==false,arm_allowed:false,pwm_valid:i.local_accel_cap_pct!==null&&i.esc_neutral_forward_limit_us!==null};
 case 'profile_switch':{const accepted=i.state==='DISARMED'&&(!i.dirty||i.confirmed_resolution===true);return {accepted,profile_id:accepted?i.to:i.from,accel_limit_pct:i.accel_limit_pct,ffb_cap_permille:i.ffb_cap_permille,calibration_valid:i.calibration_valid}}
 case 'edit_cancel':return i.stop?{active_max:i.active,ffb_output_permille:0,nvs_writes:0}:{active:i.active,nvs_writes:0};
 case 'persist':return {restore:i.old_valid&&!i.new_committed?'old_valid':null,run_allowed:false,ffb_authorized:false,arm_allowed:!i.commit_in_progress&&false};
 case 'range_change':return {wheel_calibration_valid:!(i.driver_range_supported&&i.previous!==i.candidate),arm_allowed:false};
 case 'brightness':return {duty:Math.round(i.qualified_min_duty+(i.qualified_max_duty-i.qualified_min_duty)*i.pct/100),display_off:false};
 case 'restore':return {calibration_valid:i.calibration_valid,ffb_cap_permille:i.ffb_cap_permille,wheel_range_deg:i.wheel_range_deg,run_allowed:false,ffb_authorized:false,ffb_preference:params.get(11).default,steering_expo_pct:params.get(13).default,accel_progress_pct:params.get(14).default};
 default:throw Error('unhandled '+c.kind);
 }
}
let behavioral=0,assertions=0;
for(const c of scenarios.filter(c=>!numeric.has(c.kind))){const actual=evaluate(c);for(const [k,v] of Object.entries(c.expected)){assert.deepEqual(actual[k],v,c.id+' '+k);assertions++}behavioral++}
assert.equal(behavioral,27);
const safety=json('tests/fixtures/safety/scenarios-v1.json'),v4=json('tests/fixtures/v4/behavior-v1.json');
assert.equal(new Set(safety.cases.map(c=>c.id)).size,69);
assert.equal(new Set(v4.cases.map(c=>c.id)).size,v4.cases.length);
assert.equal(v4.integration.length,24);
// Check local Markdown links against tracked paths, excluding anchor-only and external links.
const tracked=execFileSync('git',['ls-files','-z'],{encoding:'utf8'}).split('\0').filter(Boolean);
let broken=[],links=0;
for(const file of tracked.filter(p=>p.endsWith('.md'))){
 let source=fs.readFileSync(file,'utf8').replace(/^\s*```[^\n]*\n[\s\S]*?^\s*```\s*$/gm,'');
 for(const m of source.matchAll(/\[[^\]\n]+\]\(([^)\s]+)\)/g)){
  let target=m[1].split('#')[0];if(!target||/^[a-z]+:|^\/\//i.test(target))continue;
  const resolved=path.resolve(path.dirname(file),decodeURIComponent(target));
  links++;if(!fs.existsSync(resolved))broken.push(file+' -> '+target);
 }
}
assert.deepEqual(broken,[],'broken local Markdown links');
console.log(JSON.stringify({status:'abstract_preparation_only',behavioral_parameter_cases:behavioral,behavioral_assertions:assertions,base_safety_oracles_inventory_only:safety.cases.length,native_hil_oracles_inventory_only:v4.integration.length,local_links:links},null,2));

// Audit 12/12: tracked artifact inventory and approved semantic invariants.
const artifactManifest=json('hardware/vehicle/artifacts-manifest.json');
assert.equal(artifactManifest.schema_version,2);
assert.equal(artifactManifest.archives_verified,true);
let partial=false;
for(const pack of artifactManifest.packs){
 const prefix='hardware/vehicle/'+pack.revision+'/';
 const files=tracked.filter(p=>p.startsWith(prefix)).map(p=>p.slice(prefix.length));
 const actual={assembly_step:files.filter(p=>p.startsWith('00_')&&p.endsWith('.step')),part_step:files.filter(p=>p.startsWith('pieces/')&&p.endsWith('.step')),stl:files.filter(p=>p.startsWith('pieces/')&&p.endsWith('.stl')),scripts:files.filter(p=>p.endsWith('.py')),previews:files.filter(p=>p.endsWith('.png')),reports:files.filter(p=>p.endsWith('.json'))};
 const expected=Object.values(pack.expected).flat();
 assert.equal(new Set(expected).size,expected.length);
 assert.deepEqual([...expected].sort(),Object.keys(pack.sha256).sort());
 for(const hash of Object.values(pack.sha256))assert(/^[a-f0-9]{64}$/.test(hash));
 for(const k of Object.keys(actual)){
   assert.deepEqual([...actual[k]].sort(),[...pack.published[k]].sort(),pack.revision+' '+k);
   for(const rel of actual[k]){
     assert(pack.expected[k].includes(rel),'unexpected artifact '+rel);
     assert.equal(createHash('sha256').update(fs.readFileSync(prefix+rel)).digest('hex'),pack.sha256[rel],prefix+rel);
   }
   if(actual[k].length!==pack.expected[k].length)partial=true;
 }
}
assert.equal(artifactManifest.status,partial?'partial_publication':'complete_publication');
const dashboard=fs.readFileSync('docs/dashboard.md','utf8'),ux=fs.readFileSync('docs/ui-preview.md','utf8');
assert(dashboard.includes('armé NORMAL : Conduite/Rapides/Télémétrie')&&!dashboard.includes('Conduite/Télémétrie seulement'));
assert(ux.includes('Conduite ↔ Rapides')&&ux.includes('↔ Télémétrie'));
const dispatch=json('docs/dispatch-plan.json'),tasks=json('docs/dev-tasks.json').tasks;
for(const id of ['DEV-21','DEV-22','DEV-23','DEV-24']){assert(dispatch.tasks.find(t=>t.id===id).read_first.includes('hardware/vehicle/ROADMAP.md'));assert(/RV[2-7]/.test(tasks.find(t=>t.id===id).acceptance));}
const bom=fs.readFileSync('hardware/BOM.csv','utf8').trim().split(/\r?\n/).map(x=>x.split(';'));
assert(bom.every(x=>x.length===bom[0].length),'BOM column count');assert.equal(new Set(bom.slice(1).map(x=>x[0])).size,bom.length-1);
for(const id of ['12','26','27','28'])assert(bom.some(x=>x[0]===id));
console.log(JSON.stringify({artifact_publication:artifactManifest.status,semantic_checks:'PASS',qualification:'not executed'},null,2));
