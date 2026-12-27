import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import {TRACES,STATE_TRACES,build} from './sprite-trace.mjs';
import {buildHouse5Stages} from './house-5-geometry.mjs';
import {buildHouse7Stages} from './house-7-geometry.mjs';
import {buildHouse10Stages} from './house-10-geometry.mjs';
import {buildHouse11Stages} from './house-11-geometry.mjs';
import {buildHouse12Stages} from './house-12-geometry.mjs';
import {buildHouse14Stages} from './house-14-geometry.mjs';
import {buildHouse15Stages} from './house-15-geometry.mjs';
import {buildHouse17Stages} from './house-17-geometry.mjs';
import {buildHouse20Stages} from './house-20-geometry.mjs';
import {buildHouse28Stages} from './house-28-geometry.mjs';
const mat=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','cream','brick','redroof','white','blue','cabin-blue','cabin-shadow','cabin-roof','mast-stone','mast-light','mast-shadow','bay-stone','wood','grass','water','leaf','redleaf','snow','crowd','goal-white'].map(role=>[role,{source_sprite:1,source_rect:[0,0,1,1]}]));
test('snow office has the same measured footprint as office4',()=>{
  const g=TRACES[4].read([-30,-48]),q=TRACES[5]?build(TRACES[5].parts(TRACES[5].read([-30,-48]))):null;
  const x=q?Math.min(...q.flatMap(q=>q.corners.map(p=>p[0]/16))):Math.min(...buildHouse5Stages(mat)[4].parts[0].positions.map(p=>p[0]));
  assert(Math.abs(x-g.x0/16)<.01,'Snow office kept the older unrelated footprint');
});
test('hotel storeys follow the roughly nine-pixel source floor pitch',()=>{
  const m=buildHouse7Stages(mat)[4],bands=m.modules.filter(m=>m.kind==='hotel-return-band'&&m.bounds[0][0]>1.5),ys=[...new Set(bands.map(m=>m.bounds[1][1]))].sort((a,b)=>a-b);
  assert(ys[1]-ys[0]>=.28,'Hotel floors are compressed relative to the source');
});
test('fountain jet reaches the original sprite tip instead of stopping eight pixels below it',()=>{
  const m=buildHouse10Stages(mat)[4],jet=m.modules.find(m=>m.kind==='central-jet');
  const sourceY=31-jet.bounds[1][1]*32;assert(Math.abs(sourceY-.5)<2,'Incorrect source height '+sourceY);
  assert(m.modules.filter(m=>m.kind==='octagonal-rim').length>20,'The rim has disconnected corner stubs');
});
test('park conifers retain the tall and medium source profiles',()=>{
  for(const [build,originX,originY,sourceX] of [[buildHouse11Stages,31,48,31.5],[buildHouse12Stages,31,33,46.5]]){
    const [lo,hi]=build(mat)[4].modules.find(m=>m.kind==='conifer-tip').bounds;
    const x=(lo[0]+hi[0])/2,z=(lo[2]+hi[2])/2;
    assert(Math.abs(originX+32*(x-z)-sourceX)<1);
    assert(Math.abs(originY+16*(x+z)-32*hi[1])<2);
  }
});
test('office14 roof corner projects to the original highest pixel',()=>{
  const roof=buildHouse14Stages(mat)[4].modules.filter(m=>m.kind==='rear-roof-step').at(-1),[lo,hi]=roof.bounds;
  const px=32*(lo[0]-lo[2])+35,py=16*(lo[0]+lo[2])-32*hi[1]+41;
  assert(Math.abs(px-31.5)<1.5&&Math.abs(py-.5)<1.5,'Office14 source corner '+px+','+py);
});
test('office15 has a taller two-storey front wing and the original high rear block',()=>{
  const m=buildHouse15Stages(mat)[4],wing=m.modules.filter(m=>m.kind==='wing-column'),rear=m.modules.filter(m=>m.kind==='high-column');
  assert(Math.max(...wing.map(m=>m.bounds[1][1]))>.60);assert(Math.max(...rear.map(m=>m.bounds[1][1]))>1.25);
});
test('mansard16 flat crown uses grey roof source pixels, separately from red slopes',()=>{
  const p=JSON.parse(fs.readFileSync(new URL('./authored-house-sources.json',import.meta.url)))[16];assert.notEqual(p.materials.roof,p.materials.redroof);
});
test('platform17 keeps broad striped masts at the original projected columns',()=>{
  const m=buildHouse17Stages(mat)[4],caps=m.modules.filter(m=>m.kind==='stack-cap');
  assert(caps.every(m=>m.bounds[1][0]-m.bounds[0][0]>.16));
  const points=caps.map(m=>({x:32*((m.bounds[0][0]+m.bounds[1][0])/2-(m.bounds[0][2]+m.bounds[1][2])/2)+25,h:m.bounds[1][1]})).sort((a,b)=>a.h-b.h);
  assert(Math.abs(points[0].x-17.5)<1&&Math.abs(points[1].x-32.5)<1);assert(points[1].h>3);
});
test('platform17 aligns its three blue cabins with the original projected rows',()=>{
  const cabins=buildHouse17Stages(mat)[4].modules.filter(m=>m.kind==='blue-pod');
  for(const [i,[left,top]] of [[10,35],[34,29],[20,46]].entries()){
    const [[x,,z],[,height,Z]]=cabins[i].bounds;
    assert(Math.abs(25+32*(x-Z)-left)<1.5,'Cabin '+i+' left edge');
    assert(Math.abs(88+16*(x+z)-32*height-top)<1.5,'Cabin '+i+' top edge');
  }
});
test('House-18 has twin pitched roof bays and an uncovered construction center',()=>{
  const finished=TRACES[18],rafters=STATE_TRACES[1474];
  const roof=finished.parts(finished.read([-23,-20])).filter(p=>p.kind==='gable');
  assert.equal(roof.length,2);
  assert.ok(roof.every(p=>p.axis==='z'&&p.ridge>p.eaves));
  assert.equal(roof[0].x1,roof[1].x0);
  const frame=rafters.parts(rafters.read([-23,-19]));
  const ends=frame.filter(p=>p.kind==='gable');
  assert.equal(ends.length,4);
  assert.ok(ends.every(p=>p.z1-p.z0<=1.25),'Gable ends must not span the open center');
});
test('office19 has upright fronts and its grey wing stands lower than the red one',()=>{
  const t=TRACES[19],quads=build(t.parts(t.read([-28,-47]))),of=kind=>quads.find(q=>q.kind===kind).corners;
  for(const wall of ['walls-z1','walls-front'])assert.equal(new Set(of(wall).map(p=>p[2])).size,1,wall+' must be upright');
  const top=kind=>Math.max(...of(kind).map(p=>p[1]));
  assert(top('grey-roof-top')<top('walls-front')&&top('walls-front')<top('red-roof-top'),'The grey wing must stay below the walls of the red one');
  assert(of('grey-roof-top')[0][2]>of('red-roof-top')[0][2],'The grey wing stands in front');
});
test('flats27 construction grid has defined wall heights on the unseen sides too',()=>{
  const t=STATE_TRACES[1521];assert(t.parts(t.read([-19,-18])).every(p=>p.kind!=='cells'||p.heights.flat().every(h=>h===null||Number.isFinite(h))));
});
test('stadium rear red cornices project to the two peaks of sprite 1483',()=>{
  const {modules}=buildHouse20Stages(mat)[4];
  const peaks=modules.filter(m=>m.kind==='stadium-canopy').map(m=>{
    const [[x,,z],[,y]]=m.bounds;
    assert.equal(m.material,'redroof');
    return [32*(x-z),16*(x+z)-32*y];
  }).sort((a,b)=>a[0]-b[0]);
  assert.equal(peaks.length,2);
  for(const [i,x] of [-13.5,12.5].entries()){
    assert.ok(Math.abs(peaks[i][0]-x)<3&&Math.abs(peaks[i][1]+1.5)<2,'Projected peak '+peaks[i]);
  }
});
test('flats27 keeps a physical reentrant corner in finished and construction geometry',()=>{
  const g=TRACES[27].read([-19,-18]);assert(TRACES[27].parts(g).some(p=>p.kind==='cells'&&p.heights.flat().some(h=>h===null)),'Finished flats are a solid box');
  const s=STATE_TRACES[1521],f=s.parts(s.read([-19,-18]));assert(f.some(p=>p.kind==='cells'&&p.xs.length>4),'Construction must retain the same recess');
});
test('office28 preserves a raised podium and the native tall profile',()=>{
  const stages=buildHouse28Stages(mat),m=stages[4],roof=m.modules.find(m=>m.kind==='office-flat-roof'),podium=m.modules.find(m=>m.kind==='podium-platform');
  assert(roof.bounds[1][1]>2.5);assert(podium.bounds[1][1]>.4);assert.equal(m.modules.filter(m=>m.kind==='external-stair-tread').length,56);
  assert.equal(stages[2].modules.filter(module=>module.kind==='office-floor').length,0);
  assert.equal(stages[4].modules.filter(module=>module.kind==='office-floor').length,9);
});
test('platform17 blue cabins are physically connected to the supporting structure',()=>{
  const modules=buildHouse17Stages(mat)[4].modules,seen=new Set(modules.flatMap((m,i)=>m.bounds[0][1]<1e-6?[i]:[])),queue=[...seen];
  while(queue.length){const a=modules[queue.pop()].bounds;for(let i=0;i<modules.length;i++)if(!seen.has(i)){
    const b=modules[i].bounds;if([0,1,2].every(k=>Math.min(a[1][k],b[1][k])-Math.max(a[0][k],b[0][k])>=-1e-7)){seen.add(i);queue.push(i);}
  }}
  for(const [i,m] of modules.entries())if(m.kind==='blue-pod')assert(seen.has(i),'Floating blue cabin '+i);
});
