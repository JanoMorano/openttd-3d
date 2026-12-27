import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {buildHouse30Stages,HOUSE30_PHASES,HOUSE30_NATIVE_STAGES} from './house-30-geometry.mjs';
import {buildHouse31Stages,HOUSE31_PHASES,HOUSE31_NATIVE_STAGES} from './house-31-geometry.mjs';
const roles=['foundation','wall','wall-lit','trim','glass','glass-lit','roof','slab','dark','cream','brick','wood','redroof','white','blue','grass'];
const mat=sprite=>Object.fromEntries(roles.map((r,i)=>[r,{source_sprite:sprite,source_rect:[i,1,1,1]}]));
const contains=(m,p)=>p.every((v,k)=>v>m.bounds[0][k]&&v<m.bounds[1][k]);
test('actual town table native sources select exported original-stage and finished-stage contracts',async()=>{
  const table=await readFile(new URL('../../src/table/town_land.h',import.meta.url),'utf8'),entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M('));
  for(const [id,build,phases,mapping,want] of [[30,buildHouse30Stages,HOUSE30_PHASES,HOUSE30_NATIVE_STAGES,[0,2,4,4]],[31,buildHouse31Stages,HOUSE31_PHASES,HOUSE31_NATIVE_STAGES,[0,4,4,4]]]){
    assert.deepEqual(mapping,want);const sources=entries.slice(id*16,id*16+4).map(l=>Number(l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',')[2].trim())),last=sources.at(-1),models=build(mat(last));
    assert.equal(models.length,5);assert(phases[1].referenceNote&&phases[3].referenceNote);
    for(let state=0;state<4;state++){const model=models[mapping[state]];
      assert.equal(model.parts[0].indices.length>0,sources[state]!==0);if(sources[state])assert.equal(phases[mapping[state]].reference,sources[state]);if(sources[state]===last)assert.equal(mapping[state],4);
    }
  }
});
test('office30 preserves the source bulged profile, five recessed rows and substantial open foundations',()=>{
  const models=buildHouse30Stages(mat(1545)),m=models[4];
  const glass=m.modules.filter(p=>p.kind==='office30-glass');
  assert.equal(new Set(glass.map(p=>p.level??p.bounds[0][1])).size,5);
  const vertices=m.parts[0].positions;
  const widthAt=(lo,hi)=>{const xs=vertices.filter(p=>p[1]>=lo&&p[1]<=hi).map(p=>p[0]);return Math.max(...xs)-Math.min(...xs);};
  assert(widthAt(.5,1.375)>widthAt(.0375,.25)+.07,'glazed middle projects beyond the plinth');
  assert(widthAt(.5,1.375)>widthAt(1.625,1.80)+.07,'crown steps back from the glazed middle');
  const roof=m.modules.find(p=>p.kind==='office30-roof');
  const [x,,z]=roof.bounds[0];
  assert(Math.abs(16*(x+z)-32*roof.bounds[1][1]+55)<2,'far roof corner follows the vertical extent of 1545');
  assert(m.modules.filter(p=>p.kind==='office30-rib').length>=24);assert.equal(m.modules.filter(p=>p.kind==='office30-parapet').length,4);
  assert(models[0].modules.some(p=>p.kind==='office30-footing'));
  assert(Math.max(...models[0].parts[0].positions.map(p=>p[1]))>.45,'1541 already has tall exposed structural members');
  assert.equal(models[2].modules.filter(p=>p.kind==='office30-glass'||p.kind==='office30-roof').length,0);
  assert.deepEqual(new Set(glass.map(p=>p.material)),new Set(['glass','glass-lit']));
  const bay=[.22,.875,.95];assert(!models[2].modules.some(p=>contains(p,bay)));assert(glass.some(p=>contains(p,bay)));
});
test('theater31 has a broad low hall, lower white foyer canopy and physical clerestory openings',()=>{
  const models=buildHouse31Stages(mat(1553)),m=models[4];assert.equal(models[0].parts[0].indices.length,0);
  const hall=m.modules.find(p=>p.kind==='theater-hall-roof'),canopy=m.modules.find(p=>p.kind==='theater-foyer-canopy');
  assert(hall&&canopy&&hall.bounds[1][1]>canopy.bounds[1][1]+.15);assert(canopy.material==='trim');
  assert(m.modules.filter(p=>p.kind==='theater-entry-door').length>=2);assert(m.modules.some(p=>p.kind==='theater-brick-infill'));
  const window=[.22,.29,.724];assert(!models[2].modules.some(p=>contains(p,window)));assert(m.modules.some(p=>p.kind==='theater-hall-glass'&&contains(p,window)));
});
test('both geometry leaves keep finite closed-box normals, source records and compiler UV placeholders',()=>{
  for(const [build,sprite] of [[buildHouse30Stages,1545],[buildHouse31Stages,1553]])for(const m of build(mat(sprite))){const p=m.parts[0];
    assert(p.indices.length/3<6000);assert.equal(p.positions.length,m.modules.length*24);assert(p.positions.flat().every(Number.isFinite));
    for(const field of ['normals','colours','uv0','source_pixels'])assert.equal(p[field].length,p.positions.length);
    assert(p.uv0.every(v=>v[0]===0&&v[1]===0));assert(p.source_pixels.every(v=>v[0]===sprite));
    assert(p.positions.every(v=>v.every((x,k)=>x>=m.preview_bounds[0][k]&&x<=m.preview_bounds[1][k])));
    assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    for(const module of m.modules)if(module.material.startsWith('glass'))assert(module.surface_thickness<=.015||module.bounds[1].some((v,k)=>v-module.bounds[0][k]<=.015));
    for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert(n.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>0);}
  }
});
