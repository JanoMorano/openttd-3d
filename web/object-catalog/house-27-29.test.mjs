import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
const roles=['foundation','wall','trim','glass','roof','slab','dark','cream','brick','wood','redroof','white','blue'];
const materials=Object.fromEntries(roles.map((role,i)=>[role,{source_sprite:1523,source_rect:[i,1,1,1]}]));
const occupied=(m,point)=>m.modules.some(mod=>point.every((v,k)=>v>mod.bounds[0][k]&&v<mod.bounds[1][k]));
function valid(stages,phases){
  assert.equal(stages.length,5);assert.equal(phases.length,5);
  for(const [stage,m] of stages.entries()){
    assert.equal(m.stage,stage);assert.equal(m.name,phases[stage].name);assert.equal(m.parts.length,1);
    const p=m.parts[0];assert.equal(p.positions.length,m.modules.length*24);assert(p.indices.length/3<8000);
    for(const field of ['normals','colours','uv0','source_pixels'])assert.equal(p[field].length,p.positions.length);
    assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
    for(const v of p.positions)for(let k=0;k<3;k++)assert(v[k]>=m.preview_bounds[0][k]&&v[k]<=m.preview_bounds[1][k]);
    for(let i=0;i<p.indices.length;i+=3){
      const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((n,k)=>n-a[k]);
      const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      assert(n.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>0);
    }
  }
}
async function load(id){assert(existsSync(new URL(`./house-${id}-geometry.mjs`,import.meta.url)),`Missing individually authored house${id}`);return import(`./house-${id}-geometry.mjs`);}

test('house27 preserves empty native0, full-height open brick construction and a real front recess',async()=>{
  const {buildHouse27Stages,HOUSE27_PHASES,HOUSE27_NATIVE_STAGES}=await load(27),stages=buildHouse27Stages(materials);valid(stages,HOUSE27_PHASES);
  assert.deepEqual(HOUSE27_NATIVE_STAGES,[0,2,4,4],'Compiler must read the exported native-stage mapping');
  assert.deepEqual(HOUSE27_PHASES.map(p=>p.reference),[0,1521,1521,1523,1523]);assert.deepEqual(stages,buildHouse27Stages(materials));
  assert.equal(stages[0].parts[0].positions.length,0);assert.equal(stages[0].modules.length,0);
  const frame=stages[2],finished=stages[4];assert(!frame.modules.some(m=>m.material==='glass'));
  const bay=[.18,.10,.864];assert(!occupied(frame,bay));assert(occupied(finished,bay));assert(!occupied(finished,[.18,.10,.89]));
  assert(!occupied(finished,[.5,.10,.85]),'Central front notch cannot be filled by a rectangular body');
  assert(occupied(finished,[.5,.10,.644]),'Recess must have a set-back glazed facade');
  assert.equal(frame.modules.filter(m=>m.kind==='left-slab').length,5,'Native construction is already six storeys high');
  assert(finished.modules.some(m=>m.kind==='recess-entrance'));assert(finished.modules.some(m=>m.kind==='right-roof'));
});

test('house28 has a raised native podium, open full-height frame and physical reversing external stairs',async()=>{
  const {buildHouse28Stages,HOUSE28_PHASES,HOUSE28_NATIVE_STAGES}=await load(28),stages=buildHouse28Stages(materials);valid(stages,HOUSE28_PHASES);
  assert.deepEqual(HOUSE28_NATIVE_STAGES,[0,2,4,4],'Compiler must read the exported native-stage mapping');
  assert.deepEqual(HOUSE28_PHASES.map(p=>p.reference),[1531,1533,1533,1535,1535]);assert.deepEqual(stages,buildHouse28Stages(materials));
  assert(stages[0].modules.some(m=>m.kind==='podium-support'));assert(!stages[0].modules.some(m=>m.kind==='curtain-mullion'));
  for(const stage of [0,1,2,3,4]){
    const podium=stages[stage];
    assert(!occupied(podium,[.49,.02,.815]),'the opening between the foundation piers must reach the ground');
    assert(occupied(podium,[.66,.02,.82]),'the middle front pier must rise from the ground');
  }
  const windowY=.60+(.35-.28)*1.39;
  assert(!occupied(stages[2],[.382,windowY,.785]));assert(occupied(stages[4],[.382,windowY,.785]));assert(!occupied(stages[4],[.382,windowY,.798]));
  const frame=stages[2],complete=stages[4],steps=complete.modules.filter(m=>m.kind==='external-stair-tread');
  assert.equal(steps.length,56);assert.equal(frame.modules.filter(m=>m.kind==='external-stair-tread').length,56,'Native skeleton already includes external stairs');
  assert(steps[1].bounds[0][0]>steps[0].bounds[0][0]);assert(steps[8].bounds[0][0]<steps[7].bounds[0][0],'Second flight must reverse direction');
  assert(steps[7].bounds[0][1]>steps[6].bounds[0][1]);assert(steps.every(m=>m.bounds[0][2]>=.83&&m.bounds[1][2]>.95));
  assert.equal(complete.modules.filter(m=>m.kind==='external-stair-landing').length,9);assert(complete.modules.some(m=>m.kind==='external-stair-rail'));
  assert.equal(complete.modules.filter(m=>m.kind==='curtain-blue-pane').length,198);
  const [lo,hi]=complete.modules.find(m=>m.kind==='office-flat-roof').bounds;
  assert(Math.abs(32*(lo[0]-lo[2])+27-22.5)<1,'The far roof corner must align with sprite 1535');
  assert(Math.abs(16*(lo[0]+lo[2])-32*hi[1]+75)<1.5,'The office must reach the original roof height');
  assert(hi[0]-lo[0]>.85,'The window block must occupy the wide axis of the sprite');
});

test('house28 stair flights span the wider source profile and start on the podium',async()=>{
  const {buildHouse28Stages}=await load(28),stages=buildHouse28Stages(materials);
  for(const stage of [2,4]){
    const model=stages[stage],steps=model.modules.filter(m=>m.kind==='external-stair-tread');
    const landing=model.modules.find(m=>m.kind==='external-stair-landing');
    const podium=model.modules.find(m=>m.kind==='podium-platform');
    assert(Math.max(...steps.map(m=>m.bounds[1][0]))-Math.min(...steps.map(m=>m.bounds[0][0]))>.42,'1533 and 1535 both show a wide run');
    assert(steps[0].bounds[0][0]>.28,'The first run starts farther along the front wall');
    assert(landing.bounds[0][1]<podium.bounds[1][1]&&landing.bounds[0][2]<podium.bounds[1][2],'First landing intersects the podium under the stair supports');
  }
});

test('house29 preserves its empty native0 and makes the rear roof higher than the front terrace',async()=>{
  const {buildHouse29Stages,HOUSE29_PHASES,HOUSE29_NATIVE_STAGES}=await load(29),stages=buildHouse29Stages(materials);valid(stages,HOUSE29_PHASES);
  assert.deepEqual(HOUSE29_NATIVE_STAGES,[0,4,4,4],'Every nonempty native state must use the finished model');
  for(const stage of HOUSE29_NATIVE_STAGES.slice(1))assert(stages[stage].modules.some(m=>m.kind==='front-roof-terrace'),'Native states cannot select an unfinished skeleton');
  assert.deepEqual(HOUSE29_PHASES.map(p=>p.reference),[0,1537,1537,1537,1537]);assert.deepEqual(stages,buildHouse29Stages(materials));
  assert.equal(stages[0].parts[0].positions.length,0);assert(!occupied(stages[2],[.18,.10,.864]));assert(occupied(stages[4],[.18,.10,.864]));
  const complete=stages[4],roof=complete.modules.filter(m=>m.kind==='rear-gabled-roof'),terrace=complete.modules.find(m=>m.kind==='front-roof-terrace');
  assert(roof.length>=5);assert(roof.at(-1).bounds[1][2]-roof.at(-1).bounds[0][2]<roof[0].bounds[1][2]-roof[0].bounds[0][2]);
  assert(Math.max(...roof.map(m=>m.bounds[1][1]))>terrace.bounds[1][1]+.12);assert(terrace.bounds[0][2]>.55);
  assert(complete.modules.some(m=>m.kind==='terrace-parapet'));assert(complete.modules.some(m=>m.kind==='rear-gable-brick'));
  assert(HOUSE29_PHASES.slice(1,4).every(p=>p.referenceNote.includes('mezikrok')),'Inserted construction phases must not claim additional native states');
});
