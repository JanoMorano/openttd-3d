import test from 'node:test';
import assert from 'node:assert/strict';
import {buildHouse6Stages,HOUSE6_PHASES} from './house-6-geometry.mjs';
const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark'].map((role,i)=>[role,{source_sprite:1446,source_rect:[i,0,1,1]}]));
const contains=(module,point)=>point.every((v,k)=>v>module.bounds[0][k]&&v<module.bounds[1][k]);
test('townhouse keeps two brick storeys, a cream X-positive gable and a steep X-oriented roof',()=>{
  const m=buildHouse6Stages(materials)[4],mods=m.modules,roof=mods.filter(p=>p.kind==='townhouse-roof-step'),gable=mods.filter(p=>p.kind==='gable-end-step');
  assert.equal(roof.length,6);assert.equal(gable.length,6);assert(gable.every(p=>p.material==='trim'&&p.bounds[0][0]>.85));
  assert(roof.every(p=>p.bounds[1][0]-p.bounds[0][0]>.75));
  for(let i=1;i<roof.length;i++)assert(roof[i].bounds[1][2]-roof[i].bounds[0][2]<roof[i-1].bounds[1][2]-roof[i-1].bounds[0][2]);
  assert(roof[5].bounds[1][1]-roof[0].bounds[0][1]>.25);
  const windows=mods.filter(p=>p.kind==='townhouse-glass');assert(windows.some(p=>p.bounds[0][1]<.1)&&windows.some(p=>p.bounds[0][1]>.18));
  assert(mods.some(p=>p.kind==='townhouse-column'&&p.material==='wall'));assert(mods.some(p=>p.kind==='front-door'&&p.bounds[0][0]>.85));
  assert(mods.some(p=>p.kind==='front-door-lintel'));assert(mods.some(p=>p.kind==='chimney'));
});
test('townhouse stages expose real openings and preserve primary source references without alternate rotation',()=>{
  const models=buildHouse6Stages(materials);assert.equal(models.length,5);assert.deepEqual(HOUSE6_PHASES.map(p=>p.reference),[1444,1445,1445,1446,1446]);
  assert(HOUSE6_PHASES[1].referenceNote&&HOUSE6_PHASES[3].referenceNote);
  assert(!models[0].modules.some(p=>p.material==='roof'||p.material==='glass'));assert(!models[2].modules.some(p=>p.material==='roof'));
  const bay=[.26,.10,.754];assert(!models[2].modules.some(p=>contains(p,bay)));assert(models[4].modules.some(p=>contains(p,bay)&&p.material==='glass'));
  assert(models[3].modules.filter(p=>p.kind==='townhouse-roof-step').length<models[4].modules.filter(p=>p.kind==='townhouse-roof-step').length);
  for(const m of models){const p=m.parts[0];assert(p.indices.length/3<2500);assert.equal(p.positions.length,m.modules.length*24);assert.equal(p.source_pixels.length,p.positions.length);
    assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    assert(p.source_pixels.every(v=>v[0]===1446));assert(p.positions.every(v=>v.every((x,k)=>x>=m.preview_bounds[0][k]&&x<=m.preview_bounds[1][k])));
    for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
      const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];assert(n.reduce((s,v,k)=>s+v*p.normals[p.indices[i]][k],0)>0);}
  }
});
