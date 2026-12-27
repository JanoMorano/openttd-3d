import test from 'node:test';
import assert from 'node:assert/strict';

test('four native stadium 2 tiles form two parallel stands across a single pitch',async()=>{
  const materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','brick','white','grass','blue','redroof','wood','goal-white','crowd'].map(name=>[name,{source_sprite:1558,source_rect:[0,0,1,1]}]));
  const root=await import('./house-32-geometry.mjs'),stages=root.buildHouse32Stages(materials);
  assert.equal(stages.length,5);
  for(let id=32;id<=35;id++){
    const module=await import('./house-'+id+'-geometry.mjs');
    assert.deepEqual(module['buildHouse'+id+'Stages'](materials),stages,'native quadrants must not create four separate stadiums');
    assert.deepEqual(module['HOUSE'+id+'_NATIVE_STAGES'],[0,4,4,4]);
    assert.deepEqual(module['HOUSE'+id+'_PHASES'].map(p=>p.reference),Array(5).fill(1558+id-32));
    for(const phase of module['HOUSE'+id+'_PHASES'].slice(1,4))assert.match(phase.referenceNote,/autorsk|Autorsk/);
  }
  assert.ok(stages[0].modules.length>4&&stages[0].modules.every(m=>m.kind.startsWith('field-')));
  assert.ok(stages[0].modules.every(m=>m.bounds[1][1]<.03),'native empty state contains the pitch and flat markings only');
  const field=stages[0].modules.find(m=>m.kind==='field-pitch');
  assert.ok(field.bounds[0][0]<1&&field.bounds[1][0]>1&&field.bounds[0][2]<1&&field.bounds[1][2]>1,'one pitch crosses both native tile seams');
  assert.ok(!stages[2].modules.some(m=>['stadium-crowd','stadium-canopy','stadium-tiled-roof-step','stadium-field-post'].includes(m.kind)));
  assert.ok(stages[3].modules.some(m=>m.kind==='stadium-tiled-roof-step')&&!stages[3].modules.some(m=>m.kind==='stadium-crowd'));
  const final=stages[4],crowd=final.modules.filter(m=>m.kind==='stadium-crowd');
  assert.ok(crowd.length>0&&crowd.length<=48,'broad crowd sections, not per-pixel geometry');
  assert.ok(crowd.every(m=>m.bounds[1][2]<.45&&m.material==='crowd'),'the open stand uses the source crowd pattern');
  const tiles=final.modules.filter(m=>m.kind==='stadium-tiled-roof-step');
  assert.ok(tiles.length&&tiles.every(m=>m.material==='redroof'&&m.bounds[0][2]>1.5&&m.bounds[0][0]<1&&m.bounds[1][0]>1));
  assert.ok(!final.modules.some(m=>m.kind==='stadium-field-post'||m.kind==='stadium-goal-net'));
  assert.ok(!final.modules.some(m=>m.kind.startsWith('stadium-floodlight')||m.kind==='stadium-end-tier'));
  const solidAt=(point)=>final.modules.some(m=>point.every((p,k)=>p>m.bounds[0][k]&&p<m.bounds[1][k]));
  assert(!solidAt([.30,.40,1.94])&&solidAt([.30,.52,1.94]),'the arcade is an opening beneath a lintel');
  const crossbars=final.modules.filter(m=>m.kind==='stadium-goal-crossbar');
  const posts=final.modules.filter(m=>m.kind==='stadium-goal-post');
  assert.equal(crossbars.length,2);
  assert.equal(posts.length,4);
  assert.ok([...crossbars,...posts].every(part=>part.material==='goal-white'),'the uprights use the white goal pixels');
  assert.ok(posts.every(post=>post.bounds[1][1]>.5),'ragbyové tyče přesahují nad břevno');
  for(const bar of crossbars){
    const uprights=posts.filter(post=>post.bounds[0][0]===bar.bounds[0][0]);
    assert.equal(uprights.length,2);
    assert.ok(uprights.every(post=>post.bounds[1][1]>2*bar.bounds[1][1]));
  }
  assert.equal(stages[0].modules.filter(m=>m.kind==='field-transverse-line').length,5);
  assert.ok(!stages[0].modules.some(m=>/centre-circle|penalty-area|goal-area/.test(m.kind)));
  const height=s=>Math.max(...s.parts[0].positions.map(p=>p[1]));
  assert.ok(height(stages[1])<height(stages[2])&&height(stages[4])<=.80);
  for(const stage of stages){
    const mesh=stage.parts[0];
    assert.deepEqual(stage.preview_bounds,[[0,-.012,0],[2,.80,2]]);
    assert.ok(mesh.indices.length/3<7000,'stage '+stage.stage+' triangles '+mesh.indices.length/3);
    assert.equal(mesh.positions.length,stage.modules.length*24);
    assert.equal(mesh.indices.length,stage.modules.length*36);
    assert.ok(mesh.positions.every(v=>v.every((x,k)=>x>=stage.preview_bounds[0][k]&&x<=stage.preview_bounds[1][k])),'inside preview bounds');
    for(let i=0;i<mesh.indices.length;i+=3){const [a,b,c]=mesh.indices.slice(i,i+3).map(j=>mesh.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert.ok(n.reduce((s,x,k)=>s+x*mesh.normals[mesh.indices[i]][k],0)>0);}
  }
});
