import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync,mkdtempSync} from 'node:fs';
import {readFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';
import {render} from './iso-render.mjs';
import {exportHouse} from './sprite-trace-export.mjs';
import {compileAuthoredHouse} from './compile-authored-house.mjs';
import {TRACES} from './sprite-trace.mjs';
import {wavefrontOBJ} from './wavefront.mjs';

test('House-95 has a roof aerial whose crossbar is joined to its mast',()=>{
  const trace=TRACES[95],parts=trace.parts(trace.read());
  const mast=parts.find(part=>part.name==='aerial-mast');
  const crossbars=parts.filter(part=>part.name.startsWith('aerial-crossbar-'));
  const rails=parts.filter(part=>part.name.startsWith('aerial-rail-'));
  const overlaps=(a,b)=>['x','y','z'].every(axis=>
    Math.min(a[axis+'1'],b[axis+'1'])>Math.max(a[axis+'0'],b[axis+'0']));
  assert.ok(mast&&crossbars.some(bar=>overlaps(mast,bar)));
  assert.equal(rails.length,2);
  assert.ok(rails.every(rail=>crossbars.some(bar=>overlaps(rail,bar))));
});

test('alternate proposals export their own four original states and load from an independent atlas',async()=>{
  const {describePreview,loadConstructionPreview,loadPreview}=await import('./catalog-preview.js');
  const dir=mkdtempSync(fileURLToPath(new URL('../../build/v2/house-appearance-test-',import.meta.url)));
  for(const [id,sprites,appearance=2] of [[0,[1421,1422,1425,1425],1],[6,[1502,1504,1506,1506]],[24,[1494,1494,1494,1494],1],[24,[1488,1488,1488,1488]],[24,[1490,1490,1490,1490],3],[26,[1571,1573,1575,1575],1],[26,[1508,1510,1512,1512]],[26,[1514,1516,1518,1518],3],[27,[1525,1527,1529,1529]],[28,[1547,1549,1551,1551]],[29,[0,1539,1539,1539]],[37,[0,1569,1569,1569]],[38,[0,4573,4573,4573]],[56,[4454,4455,4456,4456]],[57,[4454,4455,4456,4457]],[81,[0,4598,4598,4598],1],[81,[0,4599,4599,4599]],[81,[0,4600,4600,4600],3]]){
    const object='house-'+id,output=path.join(dir,object,'appearance-'+appearance);
    const manifest=exportHouse(id,output,appearance);
    assert.equal(manifest.object,object);
    assert.equal(manifest.appearance,appearance);
    assert.deepEqual(manifest.native.map(state=>state.source_sprite),sprites);
    assert.deepEqual(manifest.reference_sprites.map(sprite=>sprite.id),[...new Set(sprites.filter(Boolean))]);
    if(id===81&&appearance===1){
      assert(manifest.trace.silhouette_iou_snapped>=.95,'house-81 B above-ground silhouette');
      assert(manifest.trace.silhouette_iou_with_ground>=.97,'house-81 B silhouette with ground');
    }
    const json=async url=>JSON.parse(await readFile(path.join(output,url.split('/').at(-1))));
    const d=await describePreview({id:object},{status:'authored'},json,appearance);
    assert.equal(d.base,`/proposal-data/${object}/appearance-${appearance}/`);
    const texture=async url=>url;
    const phases=await Promise.all(d.construction.map((_,i)=>loadConstructionPreview(d,i,json,texture)));
    assert.equal(new Set(phases.map(phase=>JSON.stringify(phase.parts[0].positions))).size,4,object);
    for(const [i,sprite] of sprites.entries()){
      const model=await loadPreview(d,i,json,texture);
      assert.equal(model.material_source,sprite);
      assert.equal(model.parts[0].indices.length>0,sprite>0);
      assert.equal(model.texture,d.base+'atlas.png');
      assert(model.parts[0].source_pixels.every(p=>p[0]===sprite),object+' state '+i);
    }
  }
});

test('houses with multiple appearances show each distinct native sprite sequence',async()=>{
  const preview=await import('./catalog-preview.js');
  const table=await readFile(new URL('../../src/table/town_land.h',import.meta.url),'utf8');
  const entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(line=>line.trim().startsWith('M('));
  const input=new URL('../../models/v2/OBJECT-CATALOG-20261101/all-export-10/catalog.json',import.meta.url);
  const {rows}=JSON.parse(await readFile(input));
  for(let id=0;id<110;id++){
    const row=rows.find(row=>row.id==='house-'+id);
    const groups=Array.from(new Set([0,1,2,3].map(appearance=>JSON.stringify([...new Set(entries.slice(id*16+appearance*4,id*16+appearance*4+4)
      .map(line=>Number(line.split(',')[2].trim())).filter(Boolean))]))),JSON.parse);
    if(groups.length===1){
      assert.deepEqual(preview.houseSourceGroups(row.id,row.sprites),[row.sprites],row.id);
      continue;
    }
    assert.deepEqual(preview.houseSourceGroups(row.id,row.sprites).map(sprites=>sprites.map(s=>s.id)),groups,row.id);
  }
});

test('paired hotels compose native reference fragments in tile order',async()=>{
  const {houseTileReferences}=await import('./catalog-preview.js');
  const base=fileURLToPath(new URL('../../models/v2/OBJECT-CATALOG-20261101/',import.meta.url));
  const {input,directory}=JSON.parse(await readFile(path.join(base,'active-proposals.json')));
  const {rows}=JSON.parse(await readFile(path.join(input,'catalog.json')));
  for(const [id,finished] of [[66,[4475,4476]],[67,[4475,4476]],[68,[4583,4584]],[69,[4583,4584]]]){
    const object='house-'+id;
    const manifest=JSON.parse(await readFile(path.join(directory,object,'manifest.json')));
    const {sprites}=rows.find(row=>row.id===object);
    const references=houseTileReferences(manifest,sprites);
    assert.deepEqual(references.map(ref=>[ref.state,ref.width,ref.height]),[[1,82,49],[2,96,58]],object);
    assert.deepEqual(references[0].layers.map(({sprite,left,top})=>[sprite.id,left,top]),[[4473,0,0],[4474,24,3]],object);
    assert.deepEqual(references[1].layers.map(({sprite,left,top})=>[sprite.id,left,top]),[[finished[0],0,0],[finished[1],32,0]],object);
  }
});

test('House-7 and House-8 show the complete OpenGFX hotel from the same two tiles',async()=>{
  const {houseTileReferences}=await import('./catalog-preview.js');
  const input='models/v2/OBJECT-CATALOG-20261101/all-export-10';
  const {rows}=JSON.parse(await readFile(path.join(input,'catalog.json')));
  const output=mkdtempSync('build/v2/hotel-tile-reference-test-');
  for(const id of [7,8]){
    const manifest=await compileAuthoredHouse(input,path.join(output,'house-'+id),id);
    const {sprites}=rows.find(row=>row.id===manifest.object);
    const references=houseTileReferences(manifest,sprites);
    assert.deepEqual(references.map(ref=>[ref.state,ref.width,ref.height]),[[0,88,46],[1,88,83],[2,88,87]]);
    assert.deepEqual(references.map(ref=>ref.layers.map(({sprite,left,top})=>[sprite.id,left,top])),[
      [[1448,0,0],[1451,36,15]],[[1449,0,0],[1452,36,16]],[[1450,0,0],[1453,26,16]],
    ]);
  }
});

test('construction shows three textured steps before the final preview and leaves native states selectable',async()=>{
  const {describePreview,loadConstructionPreview}=await import('./catalog-preview.js');
  const base=fileURLToPath(new URL('../../models/v2/OBJECT-CATALOG-20261101/',import.meta.url));
  const active=JSON.parse(await readFile(path.join(base,'active-proposals.json')));
  for(const id of ['house-0','house-7','house-39','house-43','house-64','house-65','house-66','house-67','house-68','house-69','house-99','house-107','house-109']){
    const json=async url=>url.startsWith('/assembly-reviews/')?{active:null,variants:[]}:JSON.parse(await readFile(path.join(active.directory,url.slice(15))));
    const d=await describePreview({id},{status:'authored'},json);
    const stages=await Promise.all(d.construction.map((_,i)=>loadConstructionPreview(d,i,json,async url=>url)));
    assert.equal(d.variants.length,4,id);
    assert.equal(stages.length,4,id);
    assert.equal(new Set(stages.map(m=>JSON.stringify(m.parts.map(p=>p.positions)))).size,4,id);
    if(/^house-6[4-9]$/.test(id)){
      assert.equal(stages[1].construction_derived,true,id);
      assert.equal(stages[2].construction_derived,['house-64','house-65'].includes(id),id);
      const heights=stages.map(m=>Math.max(...m.parts.flatMap(p=>p.positions.map(v=>v[1]))));
      assert(heights.every((h,i)=>i===0||h>heights[i-1]),id+' must grow at each construction step');
    }
    for(const m of stages){
      assert.match(m.texture,/atlas\.png$/,id);
      assert(m.parts.some(p=>p.indices.length),id);
      assert(m.parts.filter(p=>p.indices.length).every(p=>p.uv0.length===p.positions.length),id);
    }
  }
});

test('the derived construction OBJ contains the rendered geometry and atlas coordinates',async()=>{
  const {describePreview,loadConstructionPreview}=await import('./catalog-preview.js');
  const {directory}=JSON.parse(await readFile('models/v2/OBJECT-CATALOG-20261101/active-proposals.json'));
  const json=async url=>JSON.parse(await readFile(path.join(directory,url.slice(15))));
  const id='house-64',description=await describePreview({id},{status:'authored'},json);
  const preview=await loadConstructionPreview(description,1,json,async()=>null);
  assert.equal(preview.construction_derived,true);
  const obj=wavefrontOBJ(preview,id,'Catalog construction preview').split('\n');
  const readVectors=prefix=>obj.filter(line=>line.startsWith(prefix+' ')).map(line=>line.split(' ').slice(1).map(Number));
  assert(obj.includes('mtllib house-64.mtl'));
  assert.deepEqual(readVectors('v'),preview.parts.flatMap(p=>p.positions));
  assert.deepEqual(readVectors('vt'),preview.parts.flatMap(p=>p.uv0.map(([u,v])=>[u,1-v])));
  const indices=obj.filter(line=>line.startsWith('f ')).flatMap(line=>line.slice(2).split(' ').map(corner=>Number(corner.split('/')[0])));
  let offset=1;
  for(const part of preview.parts){
    assert.deepEqual(indices.splice(0,part.indices.length),part.indices.map(index=>index+offset));
    offset+=part.positions.length;
  }
  assert.equal(indices.length,0);
});

test('the concrete piers and low brick walls preserve the original foundation silhouettes',async()=>{
  const dir=mkdtempSync(fileURLToPath(new URL('../../build/v2/house-foundation-test-',import.meta.url)));
  for(const [id,threshold] of [[4,.89],[5,.89],[19,.93]]){
    const output=path.join(dir,'house-'+id),m=exportHouse(id,output),state=m.native[0];
    assert(state.traced_state.silhouette_iou_snapped>=threshold,'house-'+id+' foundation');
    if(id!==19)continue;
    const source=decodePNG(await readFile(path.join(output,'source-1476.png')));
    const atlas=decodePNG(await readFile(path.join(output,m.atlas.file)));
    const model=JSON.parse(await readFile(path.join(output,state.file)));
    const [left,top]=state.traced_state.sprite_offset;
    const painted=render({...model,parts:model.parts.slice(0,1)},atlas,{...source,left,top},{sy:32}).rgba;
    let error=0,samples=0;
    for(let i=0;i<source.rgba.length;i+=4){
      if(!source.rgba[i+3])continue;
      for(let c=0;c<3;c++)error+=painted[i+3]?Math.abs(painted[i+c]-source.rgba[i+c]):255;
      samples+=3;
    }
    assert(error/samples<10,'house-19 foundation texture projection');
  }
});

test('main catalog uses authored and automatic textured proposals and preserves missing/proxy status',async()=>{
  assert(existsSync(new URL('./catalog-preview.js',import.meta.url)),'Main catalog still selects the old untextured export for authored objects');
  const {describePreview,loadPreview}=await import('./catalog-preview.js'),root=fileURLToPath(new URL('../../',import.meta.url)),base=path.join(root,'models/v2/OBJECT-CATALOG-20261101');
  const active=JSON.parse(await readFile(path.join(base,'active-proposals.json'))),catalog=JSON.parse(await readFile(path.join(active.input,'catalog.json'))),index=JSON.parse(await readFile(path.join(active.directory,'index.json')));
  const routes=url=>url.startsWith('/proposal-data/')?path.join(active.directory,url.slice(15)):path.join(active.input,url.slice(6));
  const reviews=url=>url.startsWith('/assembly-reviews/')?{active:null,variants:[]}:null;
  for(const id of ['house-0','house-1']){
    const calls=[],json=async url=>{if(reviews(url))return reviews(url);calls.push(url);return JSON.parse(await readFile(routes(url)));},textures=[];
    const d=await describePreview(catalog.rows.find(r=>r.id===id),index.rows.find(r=>r.id===id),json);
    assert.equal(d.authored,true);assert.equal(d.selected,d.variants.length-1);assert.equal(d.variants.length,4);
    const m=await loadPreview(d,d.selected,json,async url=>{textures.push(url);return decodePNG(await readFile(routes(url)));});
    assert(m.texture.rgba.some(v=>v!==0));assert(m.parts.length);assert(m.parts[0].uv0.length);assert(calls.every(url=>url.startsWith('/proposal-data/'+id+'/')),'Old model was loaded');assert.deepEqual(textures,['/proposal-data/'+id+'/atlas.png']);
  }
  const proposal=index.rows.find(r=>r.status==='automatic-uv'),row=catalog.rows.find(r=>r.id===proposal.id),read=async url=>reviews(url)||JSON.parse(await readFile(routes(url))),d=await describePreview(row,proposal,read);
  assert.equal(d.authored,false);assert.equal(d.selected,0);assert.equal(d.base,'/proposal-data/','Automatic materials are still hidden behind the old untextured mesh');
  const automatic=await loadPreview(d,0,read,async url=>decodePNG(await readFile(routes(url))));assert(automatic.texture.rgba.length);assert.equal(automatic.source_key,row.id+':0');
  const proxy=catalog.rows.find(r=>r.status==='proxy'),unchanged=await describePreview(proxy,{status:'proxy'},read);assert.equal(unchanged.base,'/data/');assert.deepEqual(unchanged.variants,proxy.variants);
  const future=await describePreview({id:'future-building',variants:[]},{status:'authored'},async url=>{assert.equal(url,'/proposal-data/future-building/manifest.json');return {object:'future-building',native:[{file:'new.json',name:'Hotovo'}]};});
  assert.equal(future.variants[0].file,'new.json');
  await assert.rejects(loadPreview(future,0,async()=>({parts:[]}),async()=>null),/textura/i,'Missing authored texture must not silently show the old model');
  await assert.rejects(describePreview({id:'missing'},{status:'authored'},async()=>{throw Error('Missing manifest');}),/Missing manifest/);
});
