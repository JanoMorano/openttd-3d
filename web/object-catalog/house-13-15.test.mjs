import test from 'node:test';
import assert from 'node:assert/strict';
import {buildHouse13Stages,HOUSE13_PHASES} from './house-13-geometry.mjs';
import {buildHouse14Stages,HOUSE14_PHASES} from './house-14-geometry.mjs';
import {buildHouse15Stages,HOUSE15_PHASES} from './house-15-geometry.mjs';

const roles=['foundation','wall','trim','glass','roof','slab','dark','cream','brick','redroof'];
const materials=sprite=>Object.fromEntries(roles.map((role,i)=>[role,{source_sprite:sprite,source_rect:[i,1,1,1]}]));
const contains=(module,point)=>point.every((v,k)=>v>module.bounds[0][k]&&v<module.bounds[1][k]);
const height=(m,kind)=>Math.max(...m.modules.filter(p=>p.kind===kind).map(p=>p.bounds[1][1]));

test('house13 is a framed three-storey square with a recessed flat roof and raised parapet',()=>{
  const models=buildHouse13Stages(materials(1460)),m=models[4],roof=m.modules.find(p=>p.kind==='office-roof'),parapet=m.modules.filter(p=>p.kind==='office-parapet');
  assert.equal(parapet.length,4);assert(roof&&roof.material==='roof');
  assert(parapet.every(p=>p.material==='trim'&&p.bounds[1][1]>roof.bounds[1][1]));
  assert.equal(m.modules.filter(p=>p.kind==='office-corner-pier').length,4);assert.equal(m.modules.filter(p=>p.kind==='office-floor-ledge').length,12);
  assert.equal(new Set(m.modules.filter(p=>p.kind==='office-glass').map(p=>p.bounds[0][1])).size,3);
  const bay=[.31,.115,.844];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='office-glass'&&contains(p,bay)));
  assert(m.modules.some(p=>p.kind==='office-door'));assert(!m.modules.some(p=>p.kind.includes('gable')));
});

test('house14 has unequal joined roof masses, a pale front gable and a shop frontage',()=>{
  const models=buildHouse14Stages(materials(1463)),m=models[4],rear=m.modules.filter(p=>p.kind==='rear-roof-step'),front=m.modules.filter(p=>p.kind==='front-roof-step');
  assert.equal(rear.length,3);assert.equal(front.length,3);assert(height(m,'rear-roof-step')>height(m,'front-roof-step')+.1);
  assert(rear.every(p=>p.bounds[1][2]<.55));assert(front.every(p=>p.bounds[0][2]>.5));
  assert(m.modules.filter(p=>p.kind==='pale-gable-step').every(p=>p.material==='trim'&&p.bounds[0][0]>.89));
  assert(m.modules.some(p=>p.kind==='shop-door'));assert(m.modules.filter(p=>p.kind==='shop-window').length>=2);
  assert.equal(new Set(m.modules.filter(p=>p.kind==='rear-glass').map(p=>p.bounds[0][1])).size,4);
  assert.equal(new Set(m.modules.filter(p=>p.kind==='front-glass').map(p=>p.bounds[0][1])).size,3);
  const bay=[.25,.11,.864];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='front-glass'&&contains(p,bay)));
});

test('house15 separates a six-storey cream rear block from a two-storey brick red-roof wing',()=>{
  const models=buildHouse15Stages(materials(1466)),m=models[4];
  assert.equal(new Set(m.modules.filter(p=>p.kind==='high-glass').map(p=>p.bounds[0][1])).size,6);
  assert.equal(new Set(m.modules.filter(p=>p.kind==='wing-glass').map(p=>p.bounds[0][1])).size,2);
  assert(m.modules.filter(p=>p.kind==='high-column').every(p=>p.material==='wall'));
  assert(m.modules.filter(p=>p.kind==='wing-column').every(p=>p.material==='brick'));
  assert(m.modules.filter(p=>p.kind==='wing-roof-step').every(p=>p.material==='redroof'&&p.bounds[0][2]>.49));
  assert.equal(m.modules.filter(p=>p.kind==='wing-roof-step').length,6);
  assert(height(m,'high-roof')>height(m,'wing-roof-step')+.10);
  const [lo,hi]=m.modules.filter(p=>p.kind==='wing-roof-step').at(-1).bounds,z=(lo[2]+hi[2])/2;
  assert(Math.abs(28+32*(lo[0]-z)-8)<1);
  assert(Math.abs(41+16*(lo[0]+z)-32*hi[1]-16)<2);
  assert.equal(m.modules.filter(p=>p.kind==='high-parapet').length,4);assert(m.modules.some(p=>p.kind==='wing-door'));
  const bay=[.18,.91,.484];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='high-glass'&&contains(p,bay)));
});

test('all three authored families keep native references, open construction, recessed glass and valid source placeholders',()=>{
  const families=[[13,buildHouse13Stages,HOUSE13_PHASES,1458],[14,buildHouse14Stages,HOUSE14_PHASES,1461],[15,buildHouse15Stages,HOUSE15_PHASES,1464]];
  const finalHeights=[];
  for(const [id,build,phases,first] of families){
    const mat=materials(first+2),models=build(mat);assert.equal(models.length,5);
    assert.deepEqual(phases.map(p=>p.reference),[first,first+1,first+1,first+2,first+2]);assert(phases[1].referenceNote&&phases[3].referenceNote);
    assert(!models[0].modules.some(p=>['glass','roof','redroof'].includes(p.material)));assert(!models[2].modules.some(p=>p.material==='glass'));
    assert(models[4].modules.some(p=>p.material==='glass'));assert(models[1].modules.length<models[2].modules.length);
    for(const model of models){
      const p=model.parts[0];assert(p.indices.length/3<7000,`house${id} triangle budget`);assert.equal(p.positions.length,model.modules.length*24);
      for(const field of ['normals','uv0','colours','source_pixels'])assert.equal(p[field].length,p.positions.length);
      assert(p.uv0.every(uv=>uv[0]===0&&uv[1]===0),'Geometry leaf must leave atlas mapping to the owning compiler');
      assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));
      assert(p.positions.every(v=>v.every((x,k)=>x>=model.preview_bounds[0][k]&&x<=model.preview_bounds[1][k])));assert(model.preview_bounds[1][1]<=1.7);
      for(const [i,module] of model.modules.entries()){
        const source=mat[module.material];assert(source,`unknown material ${module.material}`);
        assert(p.source_pixels.slice(i*24,(i+1)*24).every(s=>s[0]===source.source_sprite&&s[1]===source.source_rect[0]&&s[2]===source.source_rect[1]));
        if(module.material==='glass')assert(module.bounds[1].some((v,k)=>v-module.bounds[0][k]<=.015),'Glass must have a thin volumetric recess');
      }
      for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
        assert(n.reduce((sum,v,k)=>sum+v*p.normals[p.indices[i]][k],0)>0,'Normal and winding disagree');}
    }
    finalHeights.push(Math.max(...models[4].parts[0].positions.map(p=>p[1])));
  }
  // 1463 and 1466 both have a 68px frame at offset y=-41; their highest
  // roofs must be similar, rather than artificially making the latter taller.
  assert(finalHeights[1]>finalHeights[0]+.5&&Math.abs(finalHeights[2]-finalHeights[1])<.15);
});
