import test from 'node:test';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFile,mkdir,readdir,writeFile,symlink} from 'node:fs/promises';
import {decodePNG} from './png-rgba.mjs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {compileProposals} from './compile-proposals.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url)),input=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
test('house-1 is an authored construction study, not automatic materials on the old shape',async()=>{
  const catalog=JSON.parse(await readFile(path.join(input,'catalog.json'))),row=catalog.rows.find(r=>r.id==='house-1');
  const {existsSync}=await import('node:fs');
  // RED is the absent authored recipe, not a missing-module loader error.
  assert(existsSync(new URL('./compile-house-1.mjs',import.meta.url)),'Missing authored house-1 construction compiler');
  const {compileHouse1}=await import('./compile-house-1.mjs');
  const evidence=path.join(root,'build/v2/test-output/house-1-evidence/test-'+Date.now());await mkdir(evidence,{recursive:true});
  const manifest=await compileHouse1(input,path.join(evidence,'study'));
  assert.deepEqual(manifest.native.map(s=>[s.source_sprite,s.ground_sprite]),[[1426,3924],[1427,3924],[1428,3924],[1428,1429]]);
  assert.equal(manifest.phases.length,5);assert.equal(manifest.native.length,4);
  assert.equal(manifest.acceptance,'CATALOG_ONLY_PENDING_VISUAL_REVIEW');
  assert(manifest.texture_pages?.length>=10,'Long facade modules need detailed tiled UV pages, not stretched 2x2 colour samples');
  for(const name of ['cream','brick','roof']){
    const tile=manifest.texture_pages.find(p=>p.material===name);assert(tile,'Missing detailed '+name+' surface');
    assert(new Set(tile.source_pixel_map.map(p=>p.join(','))).size>=12,'Surface '+name+' still repeats too few original pixels');
  }
  const again=path.join(evidence,'again');await compileHouse1(input,again);
  for(const file of await readdir(again))assert((await readFile(path.join(evidence,'study',file))).equals(await readFile(path.join(again,file))),'Non-deterministic '+file);
  await assert.rejects(compileHouse1(input,again),{code:'EEXIST'});
  const atlas=decodePNG(await readFile(path.join(again,'atlas.png'))),sources=new Map();
  for(const s of manifest.sources)sources.set(s.source_sprite,decodePNG(await readFile(path.join(input,s.source_file))));
  for(const page of manifest.texture_pages){
    const image=sources.get(page.source_sprite),[left,top]=page.atlas_rect,[w,h]=page.page_size;
    for(let y=0;y<h;y++)for(let x=0;x<w;x++){
      const [sx,sy]=page.source_pixel_map[(y%page.source_rect[3])*page.source_rect[2]+x%page.source_rect[2]],a=(sy*image.width+sx)*4,b=((top+y*manifest.scale+4)*atlas.width+left+x*manifest.scale+4)*4;
      assert(image.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)),'A tiled surface invented or sampled another source colour');
    }
  }
  const models=[];
  for(const file of new Set([...manifest.native,...manifest.phases].map(p=>p.file))){
    const model=JSON.parse(await readFile(path.join(again,file)));models.push(model);
    if(model.stage===0||model.stage===2){const expected=model.stage===0?1426:1427;assert(model.parts[0].source_pixels.every(p=>p[0]===expected),'Native construction surfaces must use their own source sprite');}
    assert(model.parts.reduce((n,p)=>n+p.indices.length/3,0)<6000,'Use broad structural modules, not a box per pixel');
    for(const p of model.parts){
      assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>Number.isInteger(i)&&i>=0&&i<p.positions.length));assert.equal(p.uv0.length,p.positions.length);assert(p.colours.every(c=>c.every(v=>v===1)));
      for(let i=0;i<p.positions.length;i++){
        const [u,v]=p.uv0[i];assert(u>0&&u<1&&v>0&&v<1);const [id,x,y]=p.source_pixels[i],source=sources.get(id),a=(y*source.width+x)*4,b=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert.equal(source.rgba[a+3],255);assert(source.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)),'UV samples another source pixel');
      }
    }
    assert((await readFile(path.join(again,file.replace('.json','.obj')),'utf8')).includes('mtllib house-1.mtl'));
  }
  const frame=models.find(m=>m.stage===2),finished=models.find(m=>m.stage===4);
  const column=finished.modules.findIndex(m=>m.kind==='tower-column'),uvs=finished.parts[0].uv0.slice(column*24,(column+1)*24);
  assert((Math.max(...uvs.map(p=>p[1]))-Math.min(...uvs.map(p=>p[1])))*atlas.height/manifest.scale>40,'Tall columns still stretch a tiny source patch');
  const geometry=finished.parts.map(({positions,normals,indices})=>({positions,normals,indices}));
  assert.equal(createHash('sha256').update(JSON.stringify(geometry)).digest('hex'),
    'ceeb33f19b0e96a20985378b320cf4a15c4d1c3b7d3f206ada532ca72ee1aded','User-approved geometry changed');
  assert(frame.modules.some(m=>m.kind==='wing-glass'));assert(!frame.modules.some(m=>m.kind==='tower-glass'));
  assert(finished.modules.some(m=>m.kind==='tower-glass'));assert(finished.modules.some(m=>m.kind==='tower-roof'));assert(finished.modules.some(m=>m.kind==='wing-roof'));
  const height=(m,kind)=>Math.max(...m.modules.filter(p=>p.kind===kind).map(p=>p.bounds[1][1]));assert(height(finished,'tower-roof')>height(finished,'wing-roof')+.5);
  const bay=[.0625+(.5-.0625)/6,.025+.15*.5,.9375-.037],occupied=m=>m.modules.some(p=>bay.every((v,k)=>v>p.bounds[0][k]&&v<p.bounds[1][k]));
  assert.equal(occupied(frame),false,'Tower construction bay must be physically open');assert.equal(occupied(finished),true,'Completed bay has recessed glass');
  const upperJoin=[.5-.037,.025+6.5*.15,.9375-.875/12];
  assert(finished.modules.some(p=>p.kind==='tower-glass'&&upperJoin.every((v,k)=>v>p.bounds[0][k]&&v<p.bounds[1][k])),'Tower wall above the lower wing must be enclosed');
  const fixture=path.join(evidence,'input');await mkdir(fixture);
  await writeFile(path.join(fixture,'catalog.json'),JSON.stringify({rows:[row],report:{}}));
  for(const name of ['sprites.json','sprites','meshes'])await symlink(path.join(input,name),path.join(fixture,name));
  const index=await compileProposals(fixture,path.join(evidence,'batch'));
  assert.equal(index.rows[0].status,'authored');assert.equal(index.rows[0].href,'/house-1-study.html');
  assert.equal(index.house0,false,'A house-1-only catalog must not claim house-0 data');
  console.log('Evidence:',evidence);
});
