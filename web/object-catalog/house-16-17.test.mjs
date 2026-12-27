import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';

const names=['foundation','wall','trim','glass','roof','slab','dark','cream','brick','redroof','white','blue','cabin-blue','cabin-shadow','cabin-roof','mast-stone','mast-light','mast-shadow','bay-stone'];
const materials=Object.fromEntries(names.map((name,i)=>[name,{source_sprite:1469,source_rect:[i,1,1,2]}]));
const contains=(model,point)=>model.modules.some(m=>point.every((v,k)=>v>m.bounds[0][k]&&v<m.bounds[1][k]));
function valid(stages,phases){
  assert.equal(stages.length,5);assert.equal(phases.length,5);
  for(const [stage,m] of stages.entries()){
    assert.equal(m.stage,stage);assert.equal(m.name,phases[stage].name);assert.equal(m.parts.length,1);
    const p=m.parts[0];assert.equal(p.positions.length,m.modules.length*24);assert(p.indices.length/3<7000);
    for(const field of ['normals','colours','uv0','source_pixels'])assert.equal(p[field].length,p.positions.length);
    assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    for(const v of p.positions)for(let k=0;k<3;k++)assert(v[k]>=m.preview_bounds[0][k]&&v[k]<=m.preview_bounds[1][k],'Preview bounds cut off geometry');
    for(let i=0;i<p.indices.length;i+=3){
      const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((x,k)=>x-a[k]);
      const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],normal=p.normals[p.indices[i]];
      assert(n.reduce((s,x,k)=>s+x*normal[k],0)>0,'Triangle winding must agree with its normal');
    }
  }
}

test('house16 keeps six cream storeys, recessed bays and distinct stepped mansard and side-gable roofs',async()=>{
  assert(existsSync(new URL('./house-16-geometry.mjs',import.meta.url)),'Missing authored cream mansard block');
  const {buildHouse16Stages,HOUSE16_PHASES}=await import('./house-16-geometry.mjs');
  const before=structuredClone(materials),stages=buildHouse16Stages(materials);valid(stages,HOUSE16_PHASES);
  assert.deepEqual(HOUSE16_PHASES.map(p=>p.reference),[1467,1468,1468,1469,1469]);assert.deepEqual(materials,before);assert.deepEqual(stages,buildHouse16Stages(materials));
  const [base,half,frame,partial,complete]=stages,window=[.3925,.095,.864],upperWindow=[.3925,1.34,.864];
  assert(!contains(frame,window));assert(contains(complete,window));assert(!contains(complete,[.3925,.095,.89]),'Windows must be inset behind cream columns');
  assert(contains(partial,window));assert(!contains(partial,upperWindow));assert(contains(complete,upperWindow));
  assert.equal(complete.modules.filter(m=>m.kind==='main-slab').length,5);
  assert(!base.modules.some(m=>m.material==='glass'));assert(!frame.modules.some(m=>m.kind==='main-mansard'));
  const height=m=>Math.max(...m.parts[0].positions.map(v=>v[1]));assert(height(base)<height(half));assert(height(half)<height(frame));
  const main=complete.modules.filter(m=>m.kind==='main-mansard'),wing=complete.modules.filter(m=>m.kind==='wing-gable-roof');
  assert(main.length>=4&&wing.length>=4);assert(main.every(m=>m.material==='redroof'));assert(wing.every(m=>m.material==='redroof'));
  assert(main.at(-1).bounds[1][0]-main.at(-1).bounds[0][0]<main[0].bounds[1][0]-main[0].bounds[0][0]);
  assert(complete.modules.some(m=>m.kind==='main-flat-crown'&&m.material==='roof'));
  assert(Math.max(...main.map(m=>m.bounds[1][1]))>Math.max(...wing.map(m=>m.bounds[1][1]))+.2,'Side wing must have a separate lower roof');
});

test('house17 retains native initial stacks and grows open white tiers into three blue pods',async()=>{
  assert(existsSync(new URL('./house-17-geometry.mjs',import.meta.url)),'Missing authored platform-and-stack tower');
  const {buildHouse17Stages,HOUSE17_PHASES}=await import('./house-17-geometry.mjs');
  const stages=buildHouse17Stages(materials);valid(stages,HOUSE17_PHASES);assert.deepEqual(stages,buildHouse17Stages(materials));
  assert.deepEqual(HOUSE17_PHASES.map(p=>p.reference),[1470,1471,1471,1472,1472]);
  const [native0,half,frame,partial,complete]=stages;
  for(const m of stages){
    const stacks=m.modules.filter(m=>m.kind==='stack-shaft');assert.equal(stacks.length,2);
    assert(stacks.every(stack=>stack.faceMaterials[0]==='mast-light'&&stack.faceMaterials[4]==='mast-shadow'));
    assert(Math.max(...stacks.map(m=>m.bounds[1][1]-m.bounds[0][1]))>1.5);assert(Math.abs(stacks[0].bounds[1][1]-stacks[1].bounds[1][1])>.2);
    assert.equal(m.modules.filter(m=>m.kind==='stack-blue-band').length,4,'Each stack has two physical blue stripes');
  }
  assert(!native0.modules.some(m=>m.kind==='central-post'));
  assert(half.modules.filter(m=>m.kind==='central-post').length<frame.modules.filter(m=>m.kind==='central-post').length);
  const aperture=[.5,.4*1.56,.67];assert(!contains(frame,aperture));assert(contains(complete,aperture));assert(!contains(complete,[.5,.4*1.56,.69]),'Dark panel is recessed within the white aperture');
  assert.equal(frame.modules.filter(m=>m.kind==='blue-pod').length,0);assert.equal(partial.modules.filter(m=>m.kind==='blue-pod').length,1);assert.equal(complete.modules.filter(m=>m.kind==='blue-pod').length,3);
  assert(complete.modules.filter(m=>m.kind==='blue-pod').every(pod=>pod.faceMaterials[2]==='cabin-roof'&&pod.faceMaterials[4]==='cabin-shadow'));
  const shelves=complete.modules.filter(m=>m.kind==='projecting-platform');assert(shelves.some(m=>m.bounds[1][0]>.8)&&shelves.some(m=>m.bounds[0][0]<.25));
  assert.equal(complete.modules.filter(m=>m.kind==='central-floor').length,5);
});
