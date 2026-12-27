import test from 'node:test';
import assert from 'node:assert/strict';
import {buildHouse24Stages,HOUSE24_PHASES} from './house-24-geometry.mjs';
import {buildHouse25Stages,HOUSE25_PHASES} from './house-25-geometry.mjs';
import {buildHouse26Stages,HOUSE26_PHASES} from './house-26-geometry.mjs';
import * as house24 from './house-24-geometry.mjs';
import * as house25 from './house-25-geometry.mjs';
import * as house26 from './house-26-geometry.mjs';
const roles=['foundation','wall','trim','glass','roof','slab','dark','cream','brick','wood','redroof'];
const materials=sprite=>Object.fromEntries(roles.map((role,i)=>[role,{source_sprite:sprite,source_rect:[i,1,1,1]}]));
const contains=(module,point)=>point.every((v,k)=>v>module.bounds[0][k]&&v<module.bounds[1][k]);
const top=(model,kind)=>Math.max(...model.modules.filter(m=>m.kind===kind).map(m=>m.bounds[1][1]));

test('native stage mapping exports select the actual empty or finished model consumed by the compiler',()=>{
  for(const [module,id,expected,present] of [[house24,24,[4,4,4,4],[true,true,true,true]],[house25,25,[0,4,4,4],[false,true,true,true]],[house26,26,[0,0,4,4],[false,false,true,true]]]){
    const mapping=module['HOUSE'+id+'_NATIVE_STAGES'];assert.deepEqual(mapping,expected,`Missing or incorrect compiler export HOUSE${id}_NATIVE_STAGES`);
    const models=module['buildHouse'+id+'Stages'](materials(id===24?1492:id===25?1496:1500));
    assert.deepEqual(mapping.map(stage=>models[stage].parts.some(p=>p.indices.length>0)),present);
  }
});

test('house24 has perpendicular steep roofs, a framed dormer and a smaller attached annex',()=>{
  const models=buildHouse24Stages(materials(1492)),m=models[4],main=m.modules.filter(p=>p.kind==='old-main-roof-step'),cross=m.modules.filter(p=>p.kind==='old-cross-roof-step');
  assert.equal(main.length,5);assert.equal(cross.length,5);assert(main.every(p=>p.material==='redroof'&&p.bounds[1][0]-p.bounds[0][0]>.55));
  assert(cross.every(p=>p.material==='redroof'&&p.bounds[1][2]-p.bounds[0][2]>.36));
  assert(top(m,'annex-roof')<top(m,'old-cross-roof-step')-.15);assert(m.modules.some(p=>p.kind==='dormer-window'&&p.material==='glass'));
  assert(m.modules.filter(p=>p.kind==='dormer-jamb').length>=2);assert(m.modules.some(p=>p.kind==='old-house-door'));
  const bay=[.19,.10,.564];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='old-main-glass'&&contains(p,bay)));
  assert(models[0].parts[0].indices.length>0);assert(HOUSE24_PHASES.slice(0,4).every(p=>p.referenceNote),'Non-native construction phases must identify their proposal status');
});

test('house25 is a small cream cottage with a single steep ridge, chimney and empty native start',()=>{
  const models=buildHouse25Stages(materials(1496)),m=models[4],roof=m.modules.filter(p=>p.kind==='cottage-roof-step');
  assert.equal(models[0].parts[0].indices.length,0);assert(models[1].parts[0].indices.length>0);assert.equal(roof.length,5);
  assert(roof.every(p=>p.bounds[1][0]-p.bounds[0][0]>.65));assert(roof[4].bounds[1][1]-roof[0].bounds[0][1]>.20);
  assert(m.modules.filter(p=>p.kind==='cottage-column').every(p=>p.material==='wall'));
  assert(top(m,'cottage-chimney')>top(m,'cottage-roof-step')+.05);assert(m.modules.some(p=>p.kind==='cottage-door'&&p.material==='wood'));
  const bay=[.34,.14,.734];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='cottage-glass'&&contains(p,bay)));
  assert(models[3].modules.filter(p=>p.kind==='cottage-roof-step').length<roof.length);
});

test('house26 preserves a narrow open court between flat wings below its steep rear roof',()=>{
  const models=buildHouse26Stages(materials(1500)),m=models[4];assert.equal(models[0].parts[0].indices.length,0);
  assert(m.modules.some(p=>p.kind==='left-wing-roof'));assert(m.modules.some(p=>p.kind==='right-wing-roof'));
  assert.equal(m.modules.filter(p=>p.kind==='court-rear-roof-step').length,5);
  assert(top(m,'court-rear-roof-step')>top(m,'left-wing-roof')+.20);
  assert(!m.modules.some(p=>contains(p,[.5,.10,.67])),'U courtyard was filled by a generic building volume');
  assert(m.modules.some(p=>p.kind==='court-paving'&&p.bounds[1][1]<=.015*1.15));assert(m.modules.some(p=>p.kind==='cream-strip-column'&&p.material==='trim'));
  const bay=[.5+(.24-.5)*.75,.14*1.15,.5+(.364-.5)*.75];assert(!models[2].modules.some(p=>contains(p,bay)));assert(m.modules.some(p=>p.kind==='court-rear-glass'&&contains(p,bay)));
});

test('all primary references and proposal meshes retain source placeholders, closed boxes and bounded normal winding',()=>{
  const families=[[buildHouse24Stages,HOUSE24_PHASES,1492],[buildHouse25Stages,HOUSE25_PHASES,1496],[buildHouse26Stages,HOUSE26_PHASES,1500]];
  for(const [build,phases,sprite] of families){const mat=materials(sprite),models=build(mat);assert.equal(models.length,5);assert(phases.every(p=>p.reference===sprite));
    assert(phases[1].referenceNote&&phases[3].referenceNote);assert(!models[2].modules.some(p=>p.material==='glass'||p.material==='redroof'||p.material==='roof'));
    for(const m of models){const p=m.parts[0];assert(p.indices.length/3<6000);assert.equal(p.positions.length,m.modules.length*24);
      for(const field of ['normals','colours','uv0','source_pixels'])assert.equal(p[field].length,p.positions.length);
      assert(p.uv0.every(v=>v[0]===0&&v[1]===0));assert(p.positions.flat().every(Number.isFinite));
      assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));assert(p.positions.every(v=>v.every((x,k)=>x>=m.preview_bounds[0][k]&&x<=m.preview_bounds[1][k])));
      for(const [i,module] of m.modules.entries()){
        const source=mat[module.material];assert(source);assert(p.source_pixels.slice(i*24,(i+1)*24).every(s=>s[0]===sprite&&s[1]===source.source_rect[0]&&s[2]===source.source_rect[1]));
        if(module.material==='glass')assert(module.bounds[1].some((v,k)=>v-module.bounds[0][k]<=.015));
      }
      for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
        assert(n.reduce((sum,v,k)=>sum+v*p.normals[p.indices[i]][k],0)>0);}
    }
  }
});
