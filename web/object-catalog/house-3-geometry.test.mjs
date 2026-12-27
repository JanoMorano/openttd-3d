import test from 'node:test';
import assert from 'node:assert/strict';
import {buildHouse3Stages,HOUSE3_PHASES} from './house-3-geometry.mjs';
const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark'].map((role,i)=>[role,{source_sprite:1436,source_rect:[i,0,1,1]}]));
const contains=(module,point)=>point.every((v,k)=>v>module.bounds[0][k]&&v<module.bounds[1][k]);
test('church has a cross floorplan, perpendicular gables and a centered higher bell tower',()=>{
  const m=buildHouse3Stages(materials)[4],mods=m.modules;
  assert(!mods.some(p=>contains(p,[.15,.1,.15])),'Cross-plan corner was filled into a rectangular box');
  assert(mods.some(p=>p.kind==='west-nave-foundation'));assert(mods.some(p=>p.kind==='east-nave-foundation'));
  assert(mods.some(p=>p.kind==='north-transept-foundation'));assert(mods.some(p=>p.kind==='south-transept-foundation'));
  const nave=mods.filter(p=>p.kind==='nave-roof-step'),transept=mods.filter(p=>p.kind==='transept-roof-step'),spire=mods.filter(p=>p.kind==='tower-spire-step');
  assert(nave.length>=8&&transept.length>=8&&spire.length>=5);
  assert(nave.every(p=>p.bounds[1][0]-p.bounds[0][0]>.18));assert(transept.every(p=>p.bounds[1][2]-p.bounds[0][2]>.20));
  assert(Math.max(...spire.map(p=>p.bounds[1][1]))>Math.max(...nave.map(p=>p.bounds[1][1]))+.25);
  assert(spire.every(p=>Math.abs((p.bounds[0][0]+p.bounds[1][0])/2-.625)<1e-9&&Math.abs((p.bounds[0][2]+p.bounds[1][2])/2-.5)<1e-9));
  assert(mods.some(p=>p.kind==='bell-opening'&&p.material==='dark'));assert(mods.some(p=>p.kind==='church-door'));
});
test('church phases keep construction bays open and carry helper source provenance on valid boxes',()=>{
  const models=buildHouse3Stages(materials);assert.equal(models.length,5);assert.deepEqual(HOUSE3_PHASES.map(p=>p.reference),[1434,1435,1435,1436,1436]);
  assert(HOUSE3_PHASES[1].referenceNote&&HOUSE3_PHASES[3].referenceNote);
  assert(!models[0].modules.some(p=>p.material==='glass'||p.material==='roof'));
  const bay=[.15,.16,.614];assert(!models[2].modules.some(p=>contains(p,bay)));assert(models[4].modules.some(p=>contains(p,bay)&&p.material==='glass'));
  assert(!models[2].modules.some(p=>p.kind==='tower-spire-step'));assert(models[3].modules.some(p=>p.material==='roof'));
  for(const m of models){const p=m.parts[0];assert(p.indices.length/3<4000);assert.equal(p.positions.length,m.modules.length*24);assert.equal(p.source_pixels.length,p.positions.length);
    assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    assert(p.source_pixels.every(v=>v[0]===1436));assert(p.positions.every(v=>v.every((x,k)=>x>=m.preview_bounds[0][k]&&x<=m.preview_bounds[1][k])));
    for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
      const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];assert(n.reduce((s,v,k)=>s+v*p.normals[p.indices[i]][k],0)>0);}
  }
});
