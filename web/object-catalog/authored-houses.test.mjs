import test from 'node:test';
import assert from 'node:assert/strict';
import {existsSync} from 'node:fs';
import {readFile,mkdir,writeFile,symlink} from 'node:fs/promises';
import {decodePNG} from './png-rgba.mjs';
const input=new URL('../../models/v2/OBJECT-CATALOG-20261101/all-export-10/',import.meta.url);
test('houses 3–10 have individual volumetric studies, pinned source UV and native construction',async()=>{
  assert(existsSync(new URL('./compile-authored-house.mjs',import.meta.url)),'Eight additional houses still use automatic geometry, no authored compiler');
  const {compileAuthoredHouse}=await import('./compile-authored-house.mjs');
  const dir=new URL('../../build/v2/test-output/HOUSES-3-10-20261104/test-'+Date.now()+'/',import.meta.url);await mkdir(dir,{recursive:true});
  const expected=[[1430,1431,1432,1432],[1434,1435,1436,1436],[1440,1441,1442,1442],[1440,1441,4569,4569],[1444,1445,1446,1446],[1448,1449,1450,1450],[1451,1452,1453,1453],[0,0,1454,1454]];
  for(let id=2;id<=9;id++){
    const out=new URL('house-'+id+'/',dir),m=await compileAuthoredHouse(input.pathname,out.pathname,id);
    assert.equal(m.object,'house-'+id);assert.equal(m.native.length,4);assert.equal(m.phases.length,5);assert.deepEqual(m.native.map(s=>s.source_sprite),expected[id-2]);
    const atlas=decodePNG(await readFile(new URL('atlas.png',out))),sources=new Map();
    for(const s of m.sources)sources.set(s.source_sprite,decodePNG(await readFile(new URL(s.source_file,input))));
    for(const p of m.texture_pages){assert.equal(p.texels_per_world_unit,40);assert(p.source_pixel_map.length>4,'No stretched two-pixel sample');if(p.surface==='roof')assert(p.source_rect[1]+p.source_rect[3]<=Math.ceil(sources.get(p.source_sprite).height*.36),'Roof material must come from the roof, not a whole-sprite facade/background patch');}
    const models=[];
    for(const file of new Set([...m.native,...m.phases].map(s=>s.file))){
      const model=JSON.parse(await readFile(new URL(file,out)));models.push(model);
      assert(model.parts.reduce((n,p)=>n+p.indices.length/3,0)<8000);
      for(const p of model.parts){assert.equal(p.positions.length,p.uv0.length);assert.equal(p.positions.length,p.source_pixels.length);assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>i>=0&&i<p.positions.length));
        for(let i=0;i<p.positions.length;i++){const [u,v]=p.uv0[i];assert(u>0&&u<1&&v>0&&v<1);const [id,x,y]=p.source_pixels[i],source=sources.get(id),a=(y*source.width+x)*4,b=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;assert.equal(source.rgba[a+3],255);assert(source.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)),'UV must sample its recorded source pixel');}
      }
    }
    const done=models.find(s=>s.stage===4);
    assert(done.modules.length>8,'New authored shape cannot be a generic placeholder');
    if(id<9){assert(models.find(s=>s.stage===2).modules.every(s=>!s.kind.endsWith('-glass')));assert(done.modules.some(s=>s.kind.includes('roof')));}
    else{for(const state of [0,1]){const empty=JSON.parse(await readFile(new URL(m.native[state].file,out)));assert.equal(empty.modules.length,0,'Native empty statue state was fabricated');}}
    await assert.rejects(compileAuthoredHouse(input.pathname,out.pathname,id),{code:'EEXIST'});
  }
  const fixture=new URL('input/',dir);await mkdir(fixture);
  const catalog=JSON.parse(await readFile(new URL('catalog.json',input)));catalog.rows=catalog.rows.filter(r=>r.id==='house-2');
  await writeFile(new URL('catalog.json',fixture),JSON.stringify(catalog));for(const name of ['sprites','sprites.json'])await symlink(new URL(name,input).pathname,new URL(name,fixture));
  const {compileProposals}=await import('./compile-proposals.mjs'),index=await compileProposals(fixture.pathname,new URL('batch/',dir).pathname,{house0:false});
  assert.equal(index.rows[0].status,'authored');assert.equal(index.rows[0].href,'/house-2-study.html');assert.equal(index.report.authored,1);
  console.log('Evidence:',dir.pathname);
});
