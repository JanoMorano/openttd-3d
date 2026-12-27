import test from 'node:test';
import assert from 'node:assert/strict';
import {mkdtemp,readFile} from 'node:fs/promises';
import {compileHouse0} from './compile-house-0.mjs';
import * as segments from './segment-model.js';

test('two independent pairs preserve full vertical geometry and UV from base to roof',async()=>{
  assert.equal(typeof segments.composePairs,'function','Editor supports only one target quarter; two pairs are missing');
  const active=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json'));
  const dir=(await mkdtemp('build/v2/segment-pairs-test-'))+'/house-0';
  const manifest=await compileHouse0(active.input,dir);
  const target=JSON.parse(await readFile(dir+'/'+manifest.native[3].file));
  function pole(q,height){
    const p=Object.fromEntries(['positions','normals','uv0','colours'].map(k=>[k,structuredClone(target.parts[0][k].slice(0,24))]));p.indices=target.parts[0].indices.slice(0,36);
    const min=[0,1,2].map(k=>Math.min(...p.positions.map(v=>v[k]))),max=[0,1,2].map(k=>Math.max(...p.positions.map(v=>v[k])));
    p.positions=p.positions.map(v=>v.map((x,k)=>k===1?(x-min[k])/(max[k]-min[k])*height:(k===0&&q===1?.06:.56)+(x-min[k])/(max[k]-min[k])*.38));
    p.uv0=p.positions.map(v=>[.2,.1+.8*v[1]/height]);return {...target,parts:[p],preview_bounds:[[0,0,0],[1,height+.1,1]]};
  }
  const a=pole(1,3),b=pole(2,1.5),before=JSON.stringify([target,a,b]),pairs=[{source:'house-0',from:1,to:4},{source:'house-1',from:2,to:3}],m=segments.composePairs(target,[a,b],pairs);
  assert.equal(JSON.stringify([target,a,b]),before,'Compositor mutated input models');assert.equal(m.segment_pairs.length,2);
  for(const [q,height] of [[4,3],[3,1.5]]){
    const parts=m.parts.filter(p=>p.segment===q),ys=parts.flatMap(p=>p.positions.map(v=>v[1]));assert.equal(Math.min(...ys),0);assert.equal(Math.max(...ys),height,'Source was truncated along the vertical axis');
    for(const p of parts)for(let i=0;i<p.positions.length;i++)assert(Math.abs(p.uv0[i][1]-(.1+.8*p.positions[i][1]/height))<1e-12,'Full-height UV mapping was lost');
  }
  for(const p of m.parts){
    assert(p.positions.every(([x,y,z])=>(p.segment===2||p.segment===3?x>=.48-1e-9:x<=.52+1e-9)&&(p.segment===1||p.segment===2?z>=.48-1e-9:z<=.52+1e-9)));
    for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];assert(cross.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>0,'Pair reflection broke winding');}
  }
  assert.throws(()=>segments.composePairs(target,[a,b],[{from:1,to:4},{from:2,to:4}]),/cílov/i,'Conflicting targets must be explicit');
  const texture={width:536,height:2664},applied=await segments.applyChoice({...target,texture},{mode:'pairs',pairs:[{source:'house-0',from:1,to:4},{source:'house-0',from:2,to:3}]},3,async url=>JSON.parse(await readFile(dir+'/'+url.split('/').at(-1))),async()=>texture);
  assert.deepEqual(applied.segment_pairs.map(p=>[p.from,p.to]),[[1,4],[2,3]]);assert.equal(applied.texture,texture);
});
