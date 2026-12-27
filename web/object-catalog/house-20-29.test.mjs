import test from 'node:test';import assert from 'node:assert/strict';import {readFile,mkdir} from 'node:fs/promises';
import {compileAuthoredHouse} from './compile-authored-house.mjs';import {decodePNG} from './png-rgba.mjs';
const input=new URL('../../models/v2/OBJECT-CATALOG-20261101/all-export-10/',import.meta.url);
test('stadium quadrants and next six houses retain native source mapping and actual UV pixels',async()=>{
  const base=new URL('../../build/v2/test-output/CATALOG-CONTINUATION-20261104/test-next-'+Date.now()+'/',import.meta.url);await mkdir(base,{recursive:true});
  for(let id=20;id<=29;id++){
    const out=new URL('house-'+id+'/',base),m=await compileAuthoredHouse(input.pathname,out.pathname,id),atlas=decodePNG(await readFile(new URL('atlas.png',out))),sources=new Map();
    for(const s of m.sources)sources.set(s.source_sprite,decodePNG(await readFile(new URL(s.source_file,input))));
    assert.equal(m.native.length,4);assert.equal(m.phases.length,5);
    for(const state of m.native){const model=JSON.parse(await readFile(new URL(state.file,out)));assert(model.parts.reduce((n,p)=>n+p.indices.length/3,0)<9000);
      const stages={24:[4,4,4,4],25:[0,4,4,4],26:[0,0,4,4],29:[0,4,4,4]};if(stages[id])assert.equal(model.stage,stages[id][state.state],'Native geometry mapping differs from the table');
      if(state.source_sprite===0)assert(model.modules.every(p=>id<=23&&p.kind.startsWith('field-')),'No fabricated aboveground native state');
      if(id===27&&state.state===1)assert(model.parts[0].source_pixels.every(p=>p[0]===1521),'1521 must not be skipped when native0 has no aboveground sprite');
      for(const p of model.parts)for(let i=0;i<p.positions.length;i++){const [u,v]=p.uv0[i],[id,x,y]=p.source_pixels[i],source=sources.get(id);assert(u>0&&u<1&&v>0&&v<1);const a=(y*source.width+x)*4,b=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;assert.equal(source.rgba[a+3],255);assert(source.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)));}
    }
    if(id<=23){assert.deepEqual(m.footprint,[2,2]);assert.equal(m.root_object,'house-20');assert(m.texture_pages.find(p=>p.surface==='grass').source_sprite===1479);}
  }
  console.log('Evidence:',base.pathname);
});
