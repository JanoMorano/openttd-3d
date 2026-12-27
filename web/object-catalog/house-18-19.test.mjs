import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','brick','cream','wood','redroof','white'].map(name=>[name,{source_sprite:1475,source_rect:[0,0,1,1]}]));

function checkStages(stages){
  assert.equal(stages.length,5);
  assert.equal(stages[2].modules.filter(m=>m.material==='glass').length,0);
  const glass=stages.map(s=>s.modules.filter(m=>m.material==='glass').length);
  assert.ok(glass[3]>0&&glass[3]<glass[4]);
  assert.ok(Math.max(...stages[0].parts[0].positions.map(p=>p[1]))<.15);
  assert.ok(Math.max(...stages[1].parts[0].positions.map(p=>p[1]))<Math.max(...stages[2].parts[0].positions.map(p=>p[1])));
  for(const stage of stages){
    const mesh=stage.parts[0];
    assert.ok(mesh.indices.length/3<7000);
    assert.equal(mesh.positions.length,stage.modules.length*24);
    assert.equal(mesh.indices.length,stage.modules.length*36);
    for(const key of ['normals','colours','uv0','source_pixels'])assert.equal(mesh[key].length,mesh.positions.length);
    for(const p of mesh.positions)for(let axis=0;axis<3;axis++)assert.ok(Number.isFinite(p[axis])&&p[axis]>=stage.preview_bounds[0][axis]&&p[axis]<=stage.preview_bounds[1][axis]);
    for(const index of mesh.indices)assert.ok(Number.isInteger(index)&&index>=0&&index<mesh.positions.length);
    for(let i=0;i<mesh.indices.length;i+=3){
      const [a,b,c]=mesh.indices.slice(i,i+3).map(j=>mesh.positions[j]),u=b.map((n,j)=>n-a[j]),v=c.map((n,j)=>n-a[j]);
      const cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert.ok(cross.reduce((sum,n,j)=>sum+n*mesh.normals[mesh.indices[i]][j],0)>0);
    }
  }
}

test('warehouse has an open frame, upper window belt, broad hip roof and recessed sliding loading door',async()=>{
  assert.ok(existsSync(new URL('./house-18-geometry.mjs',import.meta.url)),'missing authored warehouse');
  const {buildHouse18Stages,HOUSE18_PHASES}=await import('./house-18-geometry.mjs'),stages=buildHouse18Stages(materials);
  assert.deepEqual(HOUSE18_PHASES.map(p=>p.reference),[1473,1474,1474,1475,1475]);
  checkStages(stages);
  const final=stages[4],roof=final.modules.find(m=>m.kind==='warehouse-eaves');
  assert.ok(roof.bounds[1][0]-roof.bounds[0][0]>.85&&roof.bounds[1][2]-roof.bounds[0][2]>.85);
  for(const kind of ['warehouse-loading-door','warehouse-door-recess','warehouse-ridge','warehouse-dormer'])assert.ok(final.modules.some(m=>m.kind===kind),kind);
  const windows=final.modules.filter(m=>m.kind==='warehouse-upper-glass');
  assert.ok(windows.length>=16&&windows.every(m=>m.bounds[0][1]>.25&&m.bounds[1][1]-m.bounds[0][1]<.1));
  assert.ok(final.modules.some(m=>m.kind==='warehouse-lower-panel'&&m.material==='wood'));
  assert.ok(!stages[2].modules.some(m=>m.kind==='warehouse-eaves'||m.kind==='warehouse-loading-door'));
});

test('office has joined gray three-storey frontage and a taller red-brick wing with mansard roof',async()=>{
  assert.ok(existsSync(new URL('./house-19-geometry.mjs',import.meta.url)),'missing authored two-mass office');
  const {buildHouse19Stages,HOUSE19_PHASES}=await import('./house-19-geometry.mjs'),stages=buildHouse19Stages(materials);
  assert.deepEqual(HOUSE19_PHASES.map(p=>p.reference),[1476,1477,1477,1478,1478]);
  checkStages(stages);
  const final=stages[4],front=final.modules.filter(m=>m.kind.startsWith('office-front-')),rear=final.modules.filter(m=>m.kind.startsWith('office-rear-'));
  assert.ok(front.length>20&&rear.length>20);
  assert.ok(Math.max(...rear.map(m=>m.bounds[1][1]))>Math.max(...front.map(m=>m.bounds[1][1]))*1.6);
  assert.ok(front.some(m=>m.material==='wall')&&rear.some(m=>m.material==='brick'));
  assert.ok(final.modules.some(m=>m.kind==='office-terrace-deck'&&m.material==='wood'));
  assert.ok(final.modules.some(m=>m.kind==='office-mansard-step'&&m.material==='redroof'));
  assert.ok(final.modules.some(m=>m.kind==='office-entrance-recess'));
  assert.ok(!final.modules.some(m=>['wall','brick','glass'].includes(m.material)&&m.bounds[0][0]>.14&&m.bounds[1][0]<.86&&m.bounds[0][2]>=.48&&m.bounds[1][2]<=.515&&m.bounds[0][1]>.025&&m.bounds[1][1]<=.445),'joined low wing must not have an internal facade');
  const join=final.modules.filter(m=>m.kind==='office-rear-front-glass');
  assert.ok(join.length>0&&join.every(m=>m.bounds[0][1]>.44),'high wing facade begins above the terrace at the join');
  assert.ok(final.modules.some(m=>m.kind==='office-front-glass'&&m.bounds[1][2]<.92),'front windows are recessed behind the wall edge');
});
