import test from 'node:test';import assert from 'node:assert/strict';import {readFile,mkdir} from 'node:fs/promises';
import {compileAuthoredHouse} from './compile-authored-house.mjs';import {decodePNG} from './png-rgba.mjs';
const input=new URL('../../models/v2/OBJECT-CATALOG-20261101/all-export-10/',import.meta.url);
test('houses 30–45 retain native source mapping, honest empty states and actual UV pixels',async()=>{
  const base=new URL('../../build/v2/test-output/CATALOG-CONTINUATION-20261104/test-30-45-'+Date.now()+'/',import.meta.url);await mkdir(base,{recursive:true});
  const stages={30:[0,2,4,4],31:[0,4,4,4],36:[0,1,1,4],37:[0,4,4,4],38:[0,4,4,4],39:[0,4,4,4],44:[0,2,4,4],45:[0,2,3,4],32:[0,4,4,4],33:[0,4,4,4],34:[0,4,4,4],35:[0,4,4,4],40:[0,0,4,4],41:[0,0,4,4],42:[0,0,4,4],43:[0,0,0,0]};
  for(const id of [30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45]){
    const out=new URL('house-'+id+'/',base),m=await compileAuthoredHouse(input.pathname,out.pathname,id),atlas=decodePNG(await readFile(new URL('atlas.png',out))),sources=new Map();
    for(const s of m.sources)sources.set(s.source_sprite,decodePNG(await readFile(new URL(s.source_file,input))));
    assert.equal(m.native.length,4);assert.equal(m.phases.length,5);if(id>=32&&id<=35){assert.deepEqual(m.footprint,[2,2]);assert.equal(m.root_object,'house-32');assert.equal(m.texture_pages.find(p=>p.surface==='grass').source_sprite,1554);}else if(id>=40&&id<=43){assert.deepEqual(m.footprint,[2,2]);assert.equal(m.root_object,'house-40');assert(!m.reference_sprites.some(r=>r.id===4407),'blank 1×1 sprite 4407 is not a reference');}else assert(!m.root_object);
    for(const state of m.native){const model=JSON.parse(await readFile(new URL(state.file,out)));assert(model.parts.reduce((n,p)=>n+p.indices.length/3,0)<9000);
      assert.equal(model.stage,stages[id][state.state],'house-'+id+' native '+state.state+' geometry mapping differs from the table');
      if(state.source_sprite===0||state.source_sprite===4407)assert(id>=32&&id<=35?model.modules.every(p=>p.kind.startsWith('field-')):model.modules.length===0,'No fabricated aboveground native state');
      else assert.equal(model.material_source,state.source_sprite,'house-'+id+' native '+state.state+' must keep its own source sprite');
      if(state.source_sprite===4407)assert.equal(model.material_source,4407,'house-40 keeps the blank native sprite as its own source');
      if(id===36&&state.state>0&&state.state<3)assert(model.modules.every(p=>p.kind.startsWith('tower-mast'))&&model.modules.length>0,'Native 1563 states show the masts only');
      for(const p of model.parts)for(let i=0;i<p.positions.length;i++){const [u,v]=p.uv0[i],[sid,x,y]=p.source_pixels[i],source=sources.get(sid);assert(u>0&&u<1&&v>0&&v<1);const a=(y*source.width+x)*4,b=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;assert.equal(source.rgba[a+3],255);assert(source.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)));}
      if(id===30)for(const p of model.parts)for(let i=0;i<p.indices.length;i+=3){
        const [a,b,c]=p.indices.slice(i,i+3).map(j=>p.uv0[j]);
        assert(Math.abs((b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]))>1e-18,'house-30 tapered face must retain two-dimensional UV area');
      }
    }
    const roof=m.texture_pages.find(p=>(p.surface===(id===45?'snow':id>=32&&id<=35?'redroof':id>=40&&id<=43?'glass':'roof'))&&p.source_sprite===(id>=32&&id<=35?1560:id>=40&&id<=43?4411:m.primary_sprite));assert(roof&&!roof.fallback_opaque,'house-'+id+' finished roof must isolate real roof pixels, not fall back to any opaque pixel');
    if(id===36)for(const surface of ['wall','foundation','silver'])assert(m.texture_pages.some(p=>p.surface===surface&&p.source_sprite===1565&&!p.fallback_opaque),'tower36 '+surface+' uses real tower pixels');
    if(id>=40&&id<=43)for(const [surface,sprite] of [['brick',4417],['blue',4412],['atrium',4414],['skylight',4416],['white',4413],['dark',4415]]){const page=m.texture_pages.find(p=>p.surface===surface&&p.source_sprite===sprite);assert(page&&!page.fallback_opaque,'house-'+id+' '+surface+' page from '+sprite);}
    for(const s of m.sources)assert.equal(s.license,'GPL-2.0-only');
  }
  console.log('Evidence:',base.pathname);
});
