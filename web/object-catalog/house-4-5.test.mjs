import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';

const roles=['foundation','wall','trim','glass','roof','slab','dark','snow'];
const materials=Object.fromEntries(roles.map((role,i)=>[role,{source_sprite:role==='snow'?4569:1442,source_rect:[i,2,2,3]}]));
const occupied=(model,point)=>model.modules.some(m=>point.every((v,k)=>v>m.bounds[0][k]&&v<m.bounds[1][k]));

test('office family has open construction bays, eight floors, recessed glass and a sculpted roof',async()=>{
  assert(existsSync(new URL('./house-4-geometry.mjs',import.meta.url)),'Missing individually authored office tower');
  const {buildHouse4Stages,HOUSE4_PHASES}=await import('./house-4-geometry.mjs');
  const before=structuredClone(materials),stages=buildHouse4Stages(materials);assert.equal(stages.length,5);assert.equal(HOUSE4_PHASES.length,5);
  assert.deepEqual(materials,before);assert.deepEqual(stages,buildHouse4Stages(materials),'Geometry must be deterministic');
  assert.deepEqual(HOUSE4_PHASES.map(p=>p.reference),[1440,1441,1441,1442,1442]);
  const [foundation,half,frame,partial,complete]=stages,window=[.212,.08,.824],upperWindow=[.212,1.15,.824];
  assert.equal(occupied(frame,window),false,'Construction window is a physical opening');
  assert.equal(occupied(complete,window),true,'Completed window needs inset glass');
  assert.equal(occupied(complete,[.212,.08,.85]),false,'Glass must remain behind the outer structural face');
  assert.equal(occupied(partial,window),true);assert.equal(occupied(partial,upperWindow),false);assert.equal(occupied(complete,upperWindow),true);
  assert(!foundation.modules.some(m=>m.material==='glass'));assert(!frame.modules.some(m=>m.material==='glass'));
  assert.equal(complete.modules.filter(m=>m.kind==='tower-slab').length,7,'Eight storeys need seven intermediate slabs');
  const maxY=m=>Math.max(...m.parts.flatMap(p=>p.positions.map(v=>v[1])));
  assert(maxY(foundation)<maxY(half));assert(maxY(half)<maxY(frame));
  assert(complete.modules.some(m=>m.kind==='tower-pilaster'&&m.bounds[1][1]-m.bounds[0][1]>1));
  assert.equal(occupied(complete,[.212,.1,.9]),false,'Footprint must retain recesses between projecting piers');
  assert(complete.modules.some(m=>m.kind==='tower-roof-housing'));assert(complete.modules.some(m=>m.kind==='tower-parapet'));
  for(const [stage,m] of stages.entries()){
    assert.equal(m.stage,stage);assert.equal(m.name,HOUSE4_PHASES[stage].name);
    assert(m.parts.reduce((n,p)=>n+p.indices.length/3,0)<6000);
    for(const p of m.parts){assert(p.positions.flat().every(Number.isFinite));assert.equal(p.normals.length,p.positions.length);assert.equal(p.source_pixels.length,p.positions.length);assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));}
    for(const mod of m.modules)assert(mod.bounds[0].every((v,k)=>v<mod.bounds[1][k]));
  }
});

test('snow office preserves its concrete structure and adds positive-volume roof snow only to the finish',async()=>{
  assert(existsSync(new URL('./house-5-geometry.mjs',import.meta.url)),'Missing authored snow office tower');
  const {buildHouse4Stages}=await import('./house-4-geometry.mjs'),{buildHouse5Stages,HOUSE5_PHASES}=await import('./house-5-geometry.mjs');
  const dry=buildHouse4Stages(materials),snow=buildHouse5Stages(materials);
  assert.deepEqual(HOUSE5_PHASES.map(p=>p.reference),[1440,1441,1441,4569,4569]);
  assert.equal(snow.length,5);assert.deepEqual(snow,buildHouse5Stages(materials));
  for(let stage=0;stage<5;stage++){
    assert.equal(snow[stage].parts.length,1,'The authored compiler requires one contiguous mesh');
    for(const [field,values] of Object.entries(dry[stage].parts[0]))assert.deepEqual(snow[stage].parts[0][field].slice(0,values.length),values,'Snow must preserve the concrete/glass prefix');
  }
  for(let stage=0;stage<4;stage++)assert(!snow[stage].modules.some(m=>m.material==='snow'));
  const caps=snow[4].modules.filter(m=>m.material==='snow');assert(caps.length>=5);
  assert(caps.every(m=>m.bounds[1][1]>m.bounds[0][1]&&m.bounds[0][1]>=1.225));
  const offset=dry[4].parts[0].positions.length,mesh=snow[4].parts[0];
  assert.equal(mesh.positions.length,snow[4].modules.length*24,'Module ranges must remain aligned');
  assert(mesh.source_pixels.slice(offset).every(p=>p[0]===4569));
  assert(mesh.indices.slice(dry[4].parts[0].indices.length).every(i=>i>=offset&&i<mesh.positions.length),'Snow indices must address appended vertices');
  assert(snow[4].parts.reduce((n,p)=>n+p.indices.length/3,0)<6000);
});
