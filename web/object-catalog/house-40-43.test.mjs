import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';

test('four native mall tiles share one complete 2×2 shopping centre with honest empty construction states',async()=>{
  const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','brick','white','blue','atrium','skylight'].map(name=>[name,{source_sprite:4412,source_rect:[0,0,1,1]}]));
  const root=await import('./house-40-geometry.mjs'),stages=root.buildHouse40Stages(materials);
  assert.equal(stages.length,5);
  const table=await readFile(new URL('../../src/table/town_land.h',import.meta.url),'utf8'),entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M('));
  const want={40:[[4407,4407,4412,4412],[0,0,4,4]],41:[[0,0,4414,4414],[0,0,4,4]],42:[[0,0,4416,4416],[0,0,4,4]],43:[[0,0,0,0],[0,0,0,0]]};
  for(let id=40;id<=43;id++){
    const module=await import('./house-'+id+'-geometry.mjs');
    assert.deepEqual(module['buildHouse'+id+'Stages'](materials),stages,'native quadrants must not create four separate malls');
    const sources=entries.slice(id*16,id*16+4).map(l=>Number(l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',')[2].trim()));
    assert.deepEqual(sources,want[id][0],'town table row for house-'+id);
    const mapping=module['HOUSE'+id+'_NATIVE_STAGES'],phaseSources=module['HOUSE'+id+'_PHASE_SOURCES'];
    assert.deepEqual(mapping,want[id][1]);assert.equal(phaseSources.length,5);
    for(let state=0;state<4;state++){
      if(sources[state]===0||sources[state]===4407)assert.equal(stages[mapping[state]].modules.length,0,'house-'+id+' state '+state+' has no aboveground sprite');
      else{assert.equal(mapping[state],4);assert.equal(phaseSources[mapping[state]],sources[state]);}
    }
    for(const phase of module['HOUSE'+id+'_PHASES'].slice(1,4))assert.match(phase.referenceNote,/autorsk|Autorsk/);
    assert.ok(module['HOUSE'+id+'_PHASES'].every(p=>p.reference===phaseSources[4]));
  }
  assert.equal(stages[0].modules.length,0,'the fenced site is part of the native ground sprites, not fabricated geometry');
  assert.ok(stages[1].modules.every(m=>['foundation','brick'].includes(m.material))&&stages[1].modules.some(m=>m.kind==='mall-wall'));
  assert.ok(!stages[1].modules.some(m=>m.kind==='mall-roof-deck'));
  assert.equal(stages[2].modules.find(m=>m.kind==='mall-roof-deck').material,'slab');
  assert.ok(!stages[2].modules.some(m=>m.material==='glass'||m.material==='blue'||m.material==='white'));
  const final=stages[4],kinds=k=>final.modules.filter(m=>m.kind===k);
  const clerestory=kinds('mall-clerestory-glazing');
  assert.ok(clerestory.some(({bounds:[lo,hi]})=>lo[0]>.9&&hi[0]<1.1&&lo[2]<.1&&hi[2]>1.9&&hi[1]>.45),'4412 and 4415 form one raised longitudinal clerestory');
  const roofTop=(kind)=>final.modules.flatMap((m,i)=>m.kind===kind?[final.parts[0].normals[i*24+8]]:[]);
  assert.ok(roofTop('mall-upper-roof').some(([x,y])=>x<-.2&&y>.9),'upper glass rises toward the clerestory');
  const lower=roofTop('mall-lower-roof');
  assert.ok(lower.length&&lower.every(([x,y])=>x>0&&y>.9),'lower glass falls toward the street');
  assert.ok(kinds('mall-lower-roof').some(({bounds:[lo,hi]})=>lo[0]>1&&hi[0]>1.9&&hi[2]>1.9),'4417 continues the lower glass slope');
  const gable=kinds('mall-atrium-glazing');
  assert.ok(gable.length&&gable.every(({bounds:[,hi]})=>hi[2]<.18)&&Math.max(...gable.map(({bounds:[,hi]})=>hi[0]))>1.9,'4414 is a curved end above the lower plane');
  assert.ok(stages[3].modules.some(m=>m.kind==='mall-clerestory-mullion'&&m.material==='white')&&stages[3].modules.every(m=>!['glass','blue','atrium','skylight','roof'].includes(m.material)),'frames precede the glass');
  assert.equal(kinds('mall-entrance').length,2);assert.equal(kinds('mall-entrance-canopy').length,2);
  assert.ok(kinds('mall-shopfront').length&&kinds('mall-shopfront').every(m=>m.material==='dark'));
  for(const [frontAxis,start,end] of [[2,.88,1.32],[0,.82,1.28]]){
    const alongAxis=2-frontAxis;
    const blocksApron=({kind,bounds:[lo,hi]})=>['mall-wall','mall-pier','mall-shopfront'].includes(kind)&&hi[frontAxis]>1.90&&lo[alongAxis]<end&&hi[alongAxis]>start;
    assert.ok(!final.modules.some(blocksApron),'the two street aprons have no outer brickwork or shopfronts');
    assert.ok(kinds('mall-entrance').some(({bounds:[lo,hi]})=>lo[frontAxis]>1.68&&hi[frontAxis]<1.81&&lo[alongAxis]>start&&hi[alongAxis]<end),'doors sit behind the corresponding street apron');
  }
  for(const stage of stages){
    const mesh=stage.parts[0];
    assert.deepEqual(stage.preview_bounds,[[0,-.012,0],[2,.69,2]]);
    assert.ok(mesh.indices.length/3<7000,'stage '+stage.stage+' triangles '+mesh.indices.length/3);
    assert.equal(mesh.positions.length,stage.modules.length*24);
    assert.equal(mesh.indices.length,stage.modules.length*36);
    assert.ok(mesh.positions.every(v=>v.every((x,k)=>x>=stage.preview_bounds[0][k]&&x<=stage.preview_bounds[1][k])),'inside preview bounds');
    for(let i=0;i<mesh.indices.length;i+=3){const [a,b,c]=mesh.indices.slice(i,i+3).map(j=>mesh.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert.ok(n.reduce((s,x,k)=>s+x*mesh.normals[mesh.indices[i]][k],0)>0);}
  }
});
