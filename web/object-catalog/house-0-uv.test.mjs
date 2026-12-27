import assert from 'node:assert/strict';
import test from 'node:test';
import {buildHouse0Stages} from './house-0-geometry.js';
import {readFile,readdir,mkdir,stat} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG,upscale} from './png-rgba.mjs';
import {compileHouse0} from './compile-house-0.mjs';

test('each voxel vertex identifies a real source pixel for atlas UV export',()=>{
  const stages=buildHouse0Stages(()=>[160,80,60,255]);
  for(const model of stages){
    const mesh=model.parts[0];
    assert.ok(mesh.source_pixels,'Missing source pixel identity: UV export cannot select stage-specific texture');
    assert.equal(mesh.source_pixels.length,mesh.positions.length);
    assert(mesh.source_pixels.every(p=>p.length===3&&p.every(Number.isInteger)));
  }
  assert(stages[0].parts[0].source_pixels.some(p=>p[0]===1421));
  assert(stages[2].parts[0].source_pixels.some(p=>p[0]===1422));
});

test('simplified structural model has real open construction bays and recessed finished glass',()=>{
  const stages=buildHouse0Stages(()=>[160,80,60,255]);
  for(const s of stages)assert(s.parts.reduce((n,p)=>n+p.indices.length/3,0)<6000,'Building must use structural modules, not one box per source pixel');
  const x=.0625+.25*.875,y=.024+.95/7*.5,z=.9375-.043;
  const occupied=model=>model.parts.some(m=>{
    for(let i=0;i<m.positions.length;i+=24){const p=m.positions.slice(i,i+24);if([x,y,z].every((v,k)=>v>Math.min(...p.map(p=>p[k]))&&v<Math.max(...p.map(p=>p[k]))))return true;}return false;
  });
  assert.equal(occupied(stages[2]),false,'Skeletal window bay must be physically open');
  assert.equal(occupied(stages[4]),true,'Finished window must contain a recessed solid pane');
});

test('PNG upscale conserves alpha and RGBA exactly; malformed CRC is rejected',()=>{
  const image={width:2,height:1,rgba:Buffer.from([3,17,255,255,222,100,4,0])};
  assert.deepEqual(decodePNG(encodePNG(image)),image);
  const large=upscale(image,8);
  for(let y=0;y<8;y++)for(let x=0;x<16;x++)assert(large.rgba.subarray((y*16+x)*4,(y*16+x+1)*4).equals(image.rgba.subarray(Math.floor(x/8)*4,Math.floor(x/8)*4+4)));
  const broken=encodePNG(image);broken[20]^=1;assert.throws(()=>decodePNG(broken),/CRC/);
});

test('pinned native sources compile deterministically to real atlas UVs and original state sequence',async()=>{
  const root=fileURLToPath(new URL('../../',import.meta.url)),input=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
  const evidence=path.join(root,`build/v2/test-output/house-0-uv-evidence/test-${Date.now()}`);await mkdir(evidence,{recursive:true});
  const a=path.join(evidence,'a'),b=path.join(evidence,'b');
  const manifest=await compileHouse0(input,a);await compileHouse0(input,b);
  assert.deepEqual(manifest.native.map(s=>[s.source_sprite,s.ground_sprite]),[[1421,3924],[1422,3924],[1423,3924],[1423,1424]]);
  assert.equal(manifest.uv_density,40,'Tall columns still stretch a 2x4 material patch across the entire facade height');
  const atlas=decodePNG(await readFile(path.join(a,'atlas.png'))),source=new Map();
  for(const s of manifest.sources){
    const image=decodePNG(await readFile(path.join(input,s.source_file)));source.set(s.source_sprite,image);
    const enlarged=decodePNG(await readFile(path.join(a,`source-${s.source_sprite}-8x.png`)));
    assert.equal(enlarged.width,image.width*8);assert.equal(enlarged.height,image.height*8);
    for(let y=0;y<enlarged.height;y++)for(let x=0;x<enlarged.width;x++){
      const p=(Math.floor(y/8)*image.width+Math.floor(x/8))*4;
      assert(enlarged.rgba.subarray((y*enlarged.width+x)*4,(y*enlarged.width+x+1)*4).equals(image.rgba.subarray(p,p+4)),'Upscale changed a source pixel');
    }
  }
  const files=await readdir(a);assert.deepEqual(files.sort(),(await readdir(b)).sort());
  for(const file of files){const hash=bytes=>createHash('sha256').update(bytes).digest('hex');assert.equal(hash(await readFile(path.join(a,file))),hash(await readFile(path.join(b,file))),`Non-deterministic ${file}`);}
  for(const file of files.filter(f=>f.endsWith('.json')&&f!=='manifest.json')){
    const model=JSON.parse(await readFile(path.join(a,file)));assert.equal(model.texture_file,'atlas.png');
    for(const frame of model.frame_materials){const p=model.parts[0];for(let f=0;f<6;f++){const i=frame.box*24+f*4,j=i+1,distance=Math.hypot(...p.positions[i].map((v,k)=>v-p.positions[j][k])),texels=Math.hypot((p.uv0[i][0]-p.uv0[j][0])*atlas.width/8,(p.uv0[i][1]-p.uv0[j][1])*atlas.height/8);assert(Math.abs(texels/distance-40)<1e-8,'Frame UV density changes between tall columns and short horizontal bands');}}
    for(const m of model.parts){
      assert(m.positions.flat().every(Number.isFinite));assert(m.indices.every(i=>Number.isInteger(i)&&i>=0&&i<m.positions.length));
      assert.equal(m.uv0.length,m.positions.length);assert(m.colours.every(c=>c.every(v=>v===1)));
      for(let i=0;i<m.uv0.length;i++){
        const [u,v]=m.uv0[i];assert(u>0&&u<1&&v>0&&v<1);
        const [id,x,y]=m.source_pixels[i],s=source.get(id),p=(y*s.width+x)*4,q=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
        assert(atlas.rgba.subarray(q,q+4).equals(s.rgba.subarray(p,p+4)),'UV samples the wrong source pixel');
      }
    }
    const obj=await readFile(path.join(a,file.replace('.json','.obj')),'utf8');
    assert.equal((obj.match(/^vt /gm)||[]).length,model.parts.reduce((n,p)=>n+p.positions.length,0));
    assert(obj.includes('mtllib house-0.mtl'));assert(obj.includes('usemtl OpenGFX'));
  }
  const before=(await stat(path.join(a,'manifest.json'))).mtimeMs;
  await assert.rejects(compileHouse0(input,a),{code:'EEXIST'});assert.equal((await stat(path.join(a,'manifest.json'))).mtimeMs,before);
  console.log('Evidence:',evidence);
});
