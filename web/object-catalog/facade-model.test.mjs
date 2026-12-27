import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
import {mkdtemp,readFile} from 'node:fs/promises';
import {compileHouse0} from './compile-house-0.mjs';

test('whole facades transfer windows and UV to the complete target wall, retaining its profile and roof',async()=>{
  assert(existsSync(new URL('./facade-model.js',import.meta.url)),'Missing complete facade transfer: quarters split the side wall');
  const {composeFacades,facadeLayout}=await import('./facade-model.js');
  const active=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json'));
  const authored0=(await mkdtemp('build/v2/facade-model-test-'))+'/house-0';
  const house0=await compileHouse0(active.input,authored0);
  const models={};
  for(const id of ['house-0','house-1']){
    const dir=id==='house-0'?authored0:active.directory+'/'+id;
    const manifest=id==='house-0'?house0:JSON.parse(await readFile(dir+'/manifest.json'));
    models[id]=await Promise.all(manifest.native.map(async s=>JSON.parse(await readFile(dir+'/'+s.file))));
  }
  for(const id of Object.keys(models))for(let state=0;state<4;state++){
    const target=models[id][state],donor=models[id==='house-0'?'house-1':'house-0'][state],source=id==='house-0'?'house-1':'house-0',before=JSON.stringify([target,donor]);
    const layout=facadeLayout(target,id),pairs=[{source,from:1,to:4},{source,from:2,to:3}],m=composeFacades(target,id,[donor,donor],pairs);
    assert.equal(JSON.stringify([target,donor]),before);assert.deepEqual(m.preview_bounds,target.preview_bounds);
    assert.deepEqual(m.facade_pairs,pairs);assert.deepEqual(m.parts.slice(1,target.parts.length),target.parts.slice(1).map(p=>({...p,texture_slot:0})));
    const retained=[];for(let i=0;i<target.parts[0].positions.length/24;i++)if(!layout.some(w=>w.box===i&&[3,4].includes(w.side)))retained.push(...target.parts[0].positions.slice(i*24,i*24+24));
    assert.deepEqual(m.parts[0].positions,retained,'Roof, floor, foundation or unselected wall changed');
    for(const side of [3,4]){
      const skin=m.parts.filter(p=>p.facade===side);assert(skin.length,'Missing complete side wall');
      const expected=layout.filter(w=>w.side===side),ys=skin.flatMap(p=>p.positions.map(v=>v[1]));
      assert(Math.abs(Math.min(...ys)-Math.min(...expected.map(w=>w.bounds[0][1])))<1e-9);
      assert(Math.abs(Math.max(...ys)-Math.max(...expected.map(w=>w.bounds[1][1])))<1e-9,'Facade stops below upper edge');
      const axis=side===3?0:2,us=skin.flatMap(p=>p.positions.map(v=>v[axis]));assert(Math.abs(Math.min(...us)-Math.min(...expected.map(w=>w.bounds[0][axis])))<1e-9);assert(Math.abs(Math.max(...us)-Math.max(...expected.map(w=>w.bounds[1][axis])))<1e-9,'Facade does not cover the complete side edge');
      for(const p of skin){assert(p.positions.flat().every(Number.isFinite));assert(p.uv0.flat().every(x=>x>=0&&x<=1));
        for(let i=0;i<p.indices.length;i+=3){const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.positions[j]),u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]),cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];assert(cross.reduce((s,x,k)=>s+x*p.normals[p.indices[i]][k],0)>0,'Rotated facade winding is wrong');}
      }
    }
    const identity=composeFacades(target,id,[target],[{source:id,from:1,to:1}]);
    const originalUV=layout.filter(w=>w.side===1).flatMap(w=>target.parts[0].uv0.slice(w.box*24,w.box*24+24)),copiedUV=identity.parts.find(p=>p.facade===1).uv0;
    assert.equal(copiedUV.length,originalUV.length);assert(copiedUV.every((v,i)=>v.every((x,k)=>Math.abs(x-originalUV[i][k])<1e-12)),'Identity must retain actual source UV, including upper floors');
  }
  const target=models['house-0'][3],source=models['house-1'][3],walls=facadeLayout(source,'house-1').filter(w=>w.side===2),dest=facadeLayout(target,'house-0').filter(w=>w.side===3),skin=composeFacades(target,'house-0',[source],[{source:'house-1',from:2,to:3}]).parts.find(p=>p.facade===3);
  const bottom=Math.min(...walls.map(w=>w.bounds[0][1])),top=Math.max(...walls.map(w=>w.bounds[1][1])),d0=Math.min(...dest.map(w=>w.bounds[0][1])),d1=Math.max(...dest.map(w=>w.bounds[1][1]));
  for(const [i,wall] of walls.entries())for(let v=0;v<24;v++)assert(Math.abs(skin.positions[i*24+v][1]-(d0+(source.parts[0].positions[wall.box*24+v][1]-bottom)/(top-bottom)*(d1-d0)))<1e-12,'Vertically stacked source facades overlap after fitting');
  assert.throws(()=>composeFacades(target,'house-0',[target,target],[{source:'house-0',from:1,to:4},{source:'house-0',from:2,to:4}]),/cílov/);
  const {applyChoice}=await import('./segment-model.js'),texture={width:536,height:2664};
  const applied=await applyChoice({...target,texture},{mode:'facades',target:'house-0',pairs:[{source:'house-0',from:1,to:4}]},3,async url=>JSON.parse(await readFile(authored0+'/'+url.split('/').at(-1))),async()=>texture);
  assert.equal(applied.texture,texture);assert.equal(applied.facade_pairs[0].to,4);assert(applied.facade_guides.every(f=>f.length===4));
});
