import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';

const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','brick','white','grass','blue','redroof','wood','crowd','goal-white'].map(name=>[name,{source_sprite:1483,source_rect:[0,0,1,1]}]));

test('four native stadium tiles share one complete 2×2 model and native stage mapping',async()=>{
  assert.ok(existsSync(new URL('./house-20-geometry.mjs',import.meta.url)),'missing authored whole stadium');
  const root=await import('./house-20-geometry.mjs'),stages=root.buildHouse20Stages(materials);
  assert.equal(stages.length,5);
  for(let id=20;id<=23;id++){
    const module=await import('./house-'+id+'-geometry.mjs');
    assert.deepEqual(module['buildHouse'+id+'Stages'](materials),stages,'native quadrants must not create four separate stadiums');
    assert.deepEqual(module['HOUSE'+id+'_NATIVE_STAGES'],[0,4,4,4]);
    assert.deepEqual(module['HOUSE'+id+'_PHASES'].map(p=>p.reference),Array(5).fill(1483+id-20));
    for(const phase of module['HOUSE'+id+'_PHASES'].slice(1,4))assert.match(phase.referenceNote,/autorsk|Autorsk/);
  }
  assert.ok(stages[0].modules.length>4&&stages[0].modules.every(m=>m.kind.startsWith('field-')));
  assert.ok(stages[0].modules.every(m=>m.bounds[1][1]<.03),'native empty state contains the pitch and flat markings only');
  const field=stages[0].modules.find(m=>m.kind==='field-pitch');
  assert.ok(field.bounds[0][0]<1&&field.bounds[1][0]>1&&field.bounds[0][2]<1&&field.bounds[1][2]>1,'one pitch crosses both native tile seams');
  for(const kind of ['field-touchline','field-goalline','field-halfway-line','field-centre-circle','field-penalty-area'])assert.ok(stages[0].modules.some(m=>m.kind===kind),kind);
  assert.ok(!stages[2].modules.some(m=>m.kind==='stadium-crowd'||m.kind==='stadium-canopy'));
  assert.ok(stages[3].modules.some(m=>m.kind==='stadium-canopy')&&!stages[3].modules.some(m=>m.kind==='stadium-crowd'));
  const final=stages[4];
  assert.ok(final.modules.filter(m=>m.kind==='stadium-crowd').length<=64,'broad crowd sections, not per-pixel geometry');
  assert.equal(final.modules.filter(m=>m.kind==='stadium-goal-crossbar').length,2);
  assert.equal(final.modules.filter(m=>m.kind==='stadium-goal-post').length,4);
  assert.ok(final.modules.some(m=>m.kind==='stadium-back-wall'&&m.material==='brick'));
  assert.ok(final.modules.some(m=>m.kind==='stadium-gate-recess'&&m.material==='dark'));
  const height=s=>Math.max(...s.parts[0].positions.map(p=>p[1]));
  assert.ok(height(stages[1])<height(stages[2]));
  for(const stage of stages){
    const mesh=stage.parts[0];
    assert.deepEqual(stage.preview_bounds,[[0,-.012,0],[2,.60,2]]);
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
});

test('Stadium 1 has two exposed grandstands behind the pitch and four portals in low front walls',async()=>{
  const {buildHouse20Stages}=await import('./house-20-geometry.mjs');
  const {modules}=buildHouse20Stages(materials)[4];
  const tiers=modules.filter(m=>m.kind==='stadium-tier'||m.kind==='stadium-end-stand-tier');
  assert.ok(tiers.some(m=>m.bounds[1][0]<.55&&m.bounds[1][1]>.25));
  assert.ok(tiers.some(m=>m.bounds[1][2]<.55&&m.bounds[1][1]>.25));
  assert.ok(tiers.every(m=>m.bounds[1][0]<.55||m.bounds[1][2]<.55),'the two source-facing walls have no tall seats');
  const portals=modules.filter(m=>m.kind==='stadium-gate-recess');
  assert.equal(portals.filter(m=>m.bounds[0][0]>1.8).length,2);
  assert.equal(portals.filter(m=>m.bounds[0][2]>1.8).length,2);
  assert.ok(portals.every(m=>m.bounds[1][1]<.16&&m.material==='dark'));
  const crowd=modules.filter(m=>m.kind==='stadium-crowd');
  assert.ok(crowd.length>0&&crowd.every(m=>m.material==='crowd'));
});

test('Stadium 1 follows the goal lines and touchlines of the four ground sprites',async()=>{
  const {buildHouse20Stages}=await import('./house-20-geometry.mjs');
  const [field,,,,final]=buildHouse20Stages(materials);
  const centres=(kind,axis)=>field.modules.filter(m=>m.kind===kind).map(m=>(m.bounds[0][axis]+m.bounds[1][axis])/2);
  for(const [kind,axis,expected] of [['field-goalline',0,[.41,1.55]],['field-touchline',2,[.55,1.30]]]){
    const actual=centres(kind,axis);
    assert.equal(actual.length,2);
    assert.ok(actual.every((value,i)=>Math.abs(value-expected[i])<.025),kind+' was '+actual);
  }
  assert.ok(Math.abs(centres('field-halfway-line',0)[0]-.985)<.025);
  assert.ok(Math.abs(centres('field-centre-spot',2)[0]-.92)<.025);
  assert.ok(final.modules.filter(m=>m.kind==='stadium-goal-post').every(m=>m.material==='goal-white'));
});
