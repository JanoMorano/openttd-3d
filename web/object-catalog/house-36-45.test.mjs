import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import * as house36 from './house-36-geometry.mjs';
import * as house37 from './house-37-geometry.mjs';
import * as house38 from './house-38-geometry.mjs';
import * as house39 from './house-39-geometry.mjs';
import * as house44 from './house-44-geometry.mjs';
import * as house45 from './house-45-geometry.mjs';
const roles=['foundation','wall','trim','glass','roof','slab','dark','snow','cream','brick','wood','redroof','white','blue','grass','silver'];
const mat=sprite=>Object.fromEntries(roles.map((r,i)=>[r,{source_sprite:sprite,source_rect:[i,1,1,1]}]));
const contains=(m,p)=>p.every((v,k)=>v>m.bounds[0][k]&&v<m.bounds[1][k]);
const leaves=[[house36,36,[0,1,1,4],1565],[house37,37,[0,4,4,4],1567],[house38,38,[0,4,4,4],4571],[house39,39,[0,4,4,4],4405],[house44,44,[0,2,4,4],4422],[house45,45,[0,2,3,4],4423]];
const build=(module,id,sprite)=>module['buildHouse'+id+'Stages'](mat(sprite));
test('actual town table native sources select exported original-stage and finished-stage contracts',async()=>{
  const table=await readFile(new URL('../../src/table/town_land.h',import.meta.url),'utf8'),entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M('));
  for(const [module,id,want,final] of leaves){
    const mapping=module['HOUSE'+id+'_NATIVE_STAGES'],phases=module['HOUSE'+id+'_PHASES'];assert.deepEqual(mapping,want,'HOUSE'+id+'_NATIVE_STAGES');
    const sources=entries.slice(id*16,id*16+4).map(l=>Number(l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',')[2].trim())),last=sources.at(-1),models=build(module,id,last);
    assert.equal(last,final);assert.equal(models.length,5);assert(phases[1].referenceNote&&phases[3].referenceNote);
    for(let state=0;state<4;state++){const model=models[mapping[state]];
      assert.equal(model.parts[0].indices.length>0,sources[state]!==0,'house-'+id+' state '+state);if(sources[state])assert.equal(phases[mapping[state]].reference,sources[state]);if(sources[state]===last)assert.equal(mapping[state],4);
    }
  }
});
test('tower36 keeps both masts from native 1563 onwards and only adds the stepped cylinder in authored stages',()=>{
  const models=build(house36,36,1565),m=models[4],masts=model=>model.modules.filter(p=>p.kind.startsWith('tower-mast')).length;
  assert.equal(models[0].modules.length,0);assert.equal(masts(models[1]),6);assert(models[1].modules.every(p=>p.kind.startsWith('tower-mast')),'Native 1563 state shows masts only');
  assert.equal(masts(m),6);assert.equal(new Set(m.modules.filter(p=>p.kind==='tower-glass').map(p=>p.bounds[0][1].toFixed(3))).size,9);
  assert.equal(models[2].modules.filter(p=>p.kind==='tower-glass').length,0);assert(models[3].modules.some(p=>p.kind==='tower-crane-jib'));
  const core=m.modules.filter(p=>p.kind==='tower-core');assert.equal(core.length,12);assert(core.every(p=>Math.abs((p.bounds[0][0]+p.bounds[1][0])/2-.5)<1e-9),'Slices are centred');
  const widths=core.map(p=>p.bounds[1][0]-p.bounds[0][0]);assert(widths[0]<widths[5]&&widths[11]<widths[6],'Outer slices are narrower than central slices');
  assert(m.modules.some(p=>p.kind==='tower-entry-door'));assert(m.modules.filter(p=>p.kind==='tower-roof').length===12);
  const mastTops=['tower-mast-left','tower-mast-right'].map(kind=>m.modules.filter(p=>p.kind===kind).at(-1));
  for(const [i,mast] of mastTops.entries()){
    const [[x,,z],[X,y,Z]]=mast.bounds;
    assert(Math.abs(32*((x+X-z-Z)/2)+18-[3.5,33][i])<1.5);
    assert(Math.abs(8*(x+X+z+Z)-32*y+108-[.5,14.5][i])<2);
  }
});
test('garden cottages 37/38 share one gabled body and differ only by phase references',()=>{
  const a=build(house37,37,1567),b=build(house38,38,4571);
  assert.deepEqual(a.map(m=>m.modules.map(p=>[p.kind,...p.bounds.flat()])),b.map(m=>m.modules.map(p=>[p.kind,...p.bounds.flat()])));
  assert(house38.HOUSE38_PHASES.every(p=>p.reference===4571)&&house37.HOUSE37_PHASES.every(p=>p.reference===1567));
  const m=a[4];assert.equal(m.modules.filter(p=>p.kind==='garden-cottage-roof-step').length,4);assert.equal(a[3].modules.filter(p=>p.kind==='garden-cottage-roof-step').length,2);
  assert(m.modules.some(p=>p.kind==='garden-cottage-chimney')&&m.modules.some(p=>p.kind==='garden-cottage-door'&&p.material==='wood'));
  const bay=[.33,.12,.664];assert(!a[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='garden-cottage-glass'&&contains(p,bay)));
});
test('cinema39 has a taller glazed front block, a lower dark hall roof, stepped parapet and three entries',()=>{
  const m=build(house39,39,4405)[4],front=m.modules.find(p=>p.kind==='cinema-front-roof'),hall=m.modules.find(p=>p.kind==='cinema-hall-roof');
  assert(front&&hall&&front.bounds[1][1]>hall.bounds[1][1]+.15);assert.equal(m.modules.filter(p=>p.kind==='cinema-parapet-step').length,3);
  assert.equal(m.modules.filter(p=>p.kind==='cinema-entry-door').length,3);assert(m.modules.some(p=>p.kind==='cinema-marquee'&&p.material==='trim'));
  const strips=m.modules.filter(p=>p.kind==='cinema-front-glass'&&p.bounds[1][2]>.88&&p.bounds[1][2]-p.bounds[0][2]<=.015);assert.equal(strips.length,15,'five bays on three levels face the street');
});
test('flats 44/45 share one L-shaped body and native 4420 is low walls rather than an empty lot',()=>{
  const a=build(house44,44,4422),b=build(house45,45,4423);
  assert.deepEqual(a.map(m=>m.modules.map(p=>[p.kind,...p.bounds.flat()])),b.map(m=>m.modules.map(p=>[p.kind,...p.bounds.flat()])));
  assert.deepEqual(house45.HOUSE45_PHASE_SOURCES,[4420,4421,4421,4422,4423]);assert(a[0].modules.length>0&&a[0].modules.every(p=>p.kind.endsWith('-foundation')||p.kind.endsWith('-foundation-wall')));
  assert.equal(a[2].modules.filter(p=>p.material==='glass').length,0);assert.equal(a[4].modules.filter(p=>p.kind.endsWith('-roof')).length,2);
  assert(a[4].modules.some(p=>p.kind==='flats-balcony')&&a[4].modules.some(p=>p.kind==='flats-door'));
  assert(Math.max(...a[4].modules.map(p=>p.bounds[1][1]))<=.55);
});
test('all six geometry leaves keep finite closed-box normals, source records and compiler UV placeholders',()=>{
  for(const [module,id,,sprite] of leaves)for(const m of build(module,id,sprite)){const p=m.parts[0];
    assert(p.indices.length/3<6000,'house-'+id+' stage '+m.stage+' triangles '+p.indices.length/3);assert.equal(p.positions.length,m.modules.length*24);assert(p.positions.flat().every(Number.isFinite));
    for(const field of ['normals','colours','uv0','source_pixels'])assert.equal(p[field].length,p.positions.length);
    assert(p.uv0.every(v=>v[0]===0&&v[1]===0));assert(p.source_pixels.every(v=>v[0]===sprite));
    assert(p.positions.every(v=>v.every((x,k)=>x>=m.preview_bounds[0][k]&&x<=m.preview_bounds[1][k])),'house-'+id+' stage '+m.stage+' inside preview bounds');
    assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    for(const module of m.modules)if(module.material==='glass')assert(module.bounds[1].some((v,k)=>v-module.bounds[0][k]<=.015));
    for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert(n.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>0);}
  }
});
