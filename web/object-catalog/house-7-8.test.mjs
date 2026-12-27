import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
import {mkdtemp,readFile} from 'node:fs/promises';
import {compileAuthoredHouse} from './compile-authored-house.mjs';

test('the two native hotel tiles share one connected 1×2 hotel and five structural stages',async()=>{
  assert.ok(existsSync(new URL('./house-7-geometry.mjs',import.meta.url)),'missing authored hotel geometry');
  const {buildHouse7Stages,HOUSE7_PHASES}=await import('./house-7-geometry.mjs');
  const {buildHouse8Stages,HOUSE8_PHASES}=await import('./house-8-geometry.mjs');
  const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','water'].map((name,index)=>[name,{source_sprite:1450,source_rect:[index,0,1,1]}]));
  const stages=buildHouse7Stages(materials);
  assert.equal(stages.length,5);
  assert.deepEqual(buildHouse8Stages(materials),stages,'a tile reference must not become a second independent building');
  assert.deepEqual(HOUSE7_PHASES.map(p=>p.reference),[1448,1449,1449,1450,1450]);
  assert.deepEqual(HOUSE8_PHASES.map(p=>p.reference),[1451,1452,1452,1453,1453]);
  for(const phases of [HOUSE7_PHASES,HOUSE8_PHASES])for(const phase of phases){
    for(const key of ['name','description','referenceNote'])assert.equal(typeof phase[key],'string');
    assert.match(phase.referenceNote,/1×2|1x2/);
  }
  const glassCount=stage=>stage.modules.filter(m=>m.material==='glass').length;
  assert.equal(glassCount(stages[2]),0,'the full-height construction state has open window bays');
  assert.ok(glassCount(stages[3])>0&&glassCount(stages[3])<glassCount(stages[4]));
  assert.ok(Math.max(...stages[0].parts[0].positions.map(p=>p[1]))<.15);
  assert.ok(Math.max(...stages[1].parts[0].positions.map(p=>p[1]))<Math.max(...stages[2].parts[0].positions.map(p=>p[1])));
  const final=stages[4];
  for(const kind of ['hotel-pavilion-roof','hotel-pool-water','hotel-pool-rim','hotel-balcony-floor','hotel-roof-railing','hotel-low-wing-roof'])assert.ok(final.modules.some(m=>m.kind===kind),kind);
  assert.ok(!stages[2].modules.some(m=>m.kind==='hotel-pool-water'||m.kind==='hotel-pavilion-roof'));
  assert.ok(final.modules.some(m=>m.bounds[0][0]<1&&m.bounds[1][0]>1&&m.bounds[0][1]>.1&&m.bounds[1][1]>.5),'hotel structure must bridge the native tile seam above the foundation');
  assert.ok(final.modules.some(m=>m.kind==='hotel-low-wing-roof'&&m.bounds[1][1]<.7));
  const pool=final.modules.find(m=>m.kind==='hotel-pool-water');
  assert.ok(pool.bounds[0][0]>1&&pool.bounds[0][1]>.6&&pool.material==='water');
  assert.deepEqual(final.preview_bounds.map(p=>[p[0],p[2]]),[[0,0],[2,1]]);
  assert(final.modules.find(m=>m.kind==='hotel-pavilion-roof').bounds[1][0]<1);
  for(const stage of stages){
    const mesh=stage.parts[0];
    assert.ok(mesh.indices.length/3<8000,'bounded catalog mesh');
    assert.equal(mesh.positions.length,stage.modules.length*24);
    assert.equal(mesh.indices.length,stage.modules.length*36);
    for(const key of ['normals','colours','uv0','source_pixels'])assert.equal(mesh[key].length,mesh.positions.length);
    for(const position of mesh.positions)for(let axis=0;axis<3;axis++){
      assert.ok(Number.isFinite(position[axis]));
      assert.ok(position[axis]>=stage.preview_bounds[0][axis]&&position[axis]<=stage.preview_bounds[1][axis]);
    }
    for(const index of mesh.indices)assert.ok(Number.isInteger(index)&&index>=0&&index<mesh.positions.length);
    for(let i=0;i<mesh.indices.length;i+=3){
      const [a,b,c]=mesh.indices.slice(i,i+3).map(index=>mesh.positions[index]);
      const u=b.map((v,axis)=>v-a[axis]),v=c.map((n,axis)=>n-a[axis]);
      const cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert.ok(cross.reduce((sum,n,axis)=>sum+n*mesh.normals[mesh.indices[i]][axis],0)>0,'outward nondegenerate triangles');
    }
  }
});

test('both native hotel tiles project the complete drawing onto the visible 3D faces',async()=>{
  const dir=await mkdtemp('build/v2/hotel-projected-texture-test-'),input='models/v2/OBJECT-CATALOG-20261101/all-export-10';
  for(const id of [7,8]){
    const output=`${dir}/house-${id}`,manifest=await compileAuthoredHouse(input,output,id);
    const model=JSON.parse(await readFile(output+'/'+manifest.native[3].file));
    assert(model.projected_source_faces>=20);
    const [left,top,width,height]=manifest.projection_pages[2].atlas_rect;
    const projected=model.parts[0].source_pixels.filter((_,i)=>{
      const [u,v]=model.parts[0].uv0[i],x=u*manifest.atlas.width,y=v*manifest.atlas.height;
      return x>=left&&x<left+width&&y>=top&&y<top+height;
    });
    assert.deepEqual([...new Set(projected.map(p=>p[0]))].sort(),[1450,1453]);
    assert(model.rear_window_faces?.length>=88,'All room frames and panes need their corresponding front UVs');
    for(const [back,front] of model.rear_window_faces){
      for(const key of ['uv0','source_pixels'])assert.deepEqual(
        back.map(i=>model.parts[0][key][i]),front.map(i=>model.parts[0][key][i]));
    }
  }
});
