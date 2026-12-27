import test from 'node:test';import assert from 'node:assert/strict';
import {buildHouse10Stages,HOUSE10_NATIVE_STAGES} from './house-10-geometry.mjs';
import {buildHouse11Stages,HOUSE11_NATIVE_STAGES} from './house-11-geometry.mjs';
import {buildHouse12Stages,HOUSE12_NATIVE_STAGES} from './house-12-geometry.mjs';
const materials=Object.fromEntries(['foundation','trim','water','grass','leaf','redleaf','wood'].map(s=>[s,{source_sprite:1,source_rect:[0,0,8,8]}]));
test('fountain and parks have distinct volumetric silhouettes entirely inside their UV bounds',()=>{
  const sets=[buildHouse10Stages(materials),buildHouse11Stages(materials),buildHouse12Stages(materials)];
  assert.deepEqual(HOUSE10_NATIVE_STAGES,[0,1,4,4]);assert.deepEqual(HOUSE11_NATIVE_STAGES,[0,4,4,4]);assert.deepEqual(HOUSE12_NATIVE_STAGES,[0,4,4,4]);
  for(const stages of sets)for(const m of stages){assert.equal(m.modules.length*24,m.parts[0].positions.length);for(const v of m.parts[0].positions)assert(v.every((n,k)=>n>=m.preview_bounds[0][k]&&n<=m.preview_bounds[1][k]),JSON.stringify(v));}
  const finals=sets.map(s=>s[4]);assert(finals[0].modules.some(m=>m.kind==='central-jet'));assert(finals[1].modules.some(m=>m.kind==='pond-water'));assert(!finals[2].modules.some(m=>m.kind==='pond-water'));assert(finals[2].modules.some(m=>m.kind==='autumn-crown'));assert(finals[2].modules.some(m=>m.kind==='bench-seat'));
});
