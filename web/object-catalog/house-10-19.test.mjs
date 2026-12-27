import test from 'node:test';import assert from 'node:assert/strict';
import {readFile,mkdir} from 'node:fs/promises';
import {compileAuthoredHouse} from './compile-authored-house.mjs';
import {decodePNG} from './png-rgba.mjs';
const input=new URL('../../models/v2/OBJECT-CATALOG-20261101/all-export-10/',import.meta.url);
test('next ten objects are individually authored with authentic native absence and actual UV',async()=>{
  const base=new URL('../../build/v2/test-output/CATALOG-CONTINUATION-20261104/test-'+Date.now()+'/',import.meta.url);await mkdir(base,{recursive:true});
  for(let id=10;id<=19;id++){
    const out=new URL('house-'+id+'/',base),m=await compileAuthoredHouse(input.pathname,out.pathname,id);assert.equal(m.object,'house-'+id);assert.equal(m.native.length,4);assert.equal(m.phases.length,5);
    const atlas=decodePNG(await readFile(new URL('atlas.png',out))),sources=new Map();for(const s of m.sources)sources.set(s.source_sprite,decodePNG(await readFile(new URL(s.source_file,input))));
    for(const s of m.native){
      const model=JSON.parse(await readFile(new URL(s.file,out)));assert(model.parts.reduce((n,p)=>n+p.indices.length/3,0)<9000);
      if(s.source_sprite===0)assert.equal(model.modules.length,0,'Native absence must remain empty');
      if(id===17){
        const pods=model.modules.flatMap(({kind},i)=>kind==='blue-pod'?[i]:[]);
        const rear=model.modules.flatMap(({kind},i)=>kind==='rear-blue-pod'?[i]:[]);
        if(s.source_sprite===1472){
          assert.equal(pods.length,3);assert.equal(rear.length,3);
          const part=model.parts[0];
          for(const [index,front] of pods.entries()){
            const start=front*24,end=rear[index]*24;
            const reflected=([x,y,z])=>[-z,y,-x];
            const delta=part.positions[end].map((v,k)=>v-reflected(part.positions[start])[k]);
            for(let corner=0;corner<24;corner++){
              const a=start+corner,b=end+corner;
              assert(part.positions[b].every((v,k)=>Math.abs(v-reflected(part.positions[a])[k]-delta[k])<1e-8));
              assert.deepEqual(part.uv0[b],part.uv0[a]);
              assert.deepEqual(part.source_pixels[b],part.source_pixels[a]);
            }
          }
        }else assert.equal(rear.length,0,'Native construction stages keep their original geometry');
      }
      for(const p of model.parts){assert.equal(p.positions.length,p.uv0.length);assert(p.positions.flat().every(Number.isFinite));assert(p.indices.every(i=>i>=0&&i<p.positions.length));
        for(let i=0;i<p.positions.length;i++){const [u,v]=p.uv0[i],[id,x,y]=p.source_pixels[i],source=sources.get(id);assert(u>0&&u<1&&v>0&&v<1);const a=(y*source.width+x)*4,b=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;assert.equal(source.rgba[a+3],255);assert(source.rgba.subarray(a,a+4).equals(atlas.rgba.subarray(b,b+4)),'UV source mismatch');}
      }
    }
    if([11,12].includes(id))assert.deepEqual(m.native.map(s=>s.ground_sprite),[3924,3981,3981,3981]);
    if(id===10)assert.deepEqual(m.native.map(s=>s.source_sprite),[0,0,1455,1455]);
    if(id===10)assert.equal(m.texture_pages.find(p=>p.surface==='trim').fallback_opaque,false,'Fountain rim must sample warm rim pixels, not blue water fallback');
    if(id===15)assert.deepEqual(m.texture_pages.find(p=>p.surface==='redroof').source_rect,[8,26,13,8],'Lower wing roof needs its own source region below the tall block roof');
  }
  console.log('Evidence:',base.pathname);
});
