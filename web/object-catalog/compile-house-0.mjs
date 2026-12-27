// GPL-2.0-only. Catalog authoring tool: pinned pixels -> 8x atlas + UV voxel meshes.
import {readFile,writeFile,mkdir,copyFile} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG,upscale} from './png-rgba.mjs';
import {buildHouse0Stages,HOUSE0_SOURCE,HOUSE0_PHASES} from './house-0-geometry.js';
const root=fileURLToPath(new URL('../../',import.meta.url)),sha=b=>createHash('sha256').update(b).digest('hex');
const pins={
  1421:'11d69617fc34ffdd034a09f69d35d7d1272b38674f6814309b7c3907f1d63e2e',
  1422:'f9825518428efd4926f66f73492d2e632696c6c18c30b2a5bccea2aa89fcb276',
  1423:'58c582f82233cff1d3edb540640f5c92a6a78761933d55b1afc2e6bc9f20d323',
  1424:'11d69617fc34ffdd034a09f69d35d7d1272b38674f6814309b7c3907f1d63e2e',
  1425:'34baa6bddfb1ba616ddd040e34b8ac0626e9fd916f216ce5e4c0939b0cc76b1b',
  3924:'45e066014b791228b8af0fa7640cabdb42fc2254dcbb375a5cd9d46d6021a670',
};
const scale=8;
export async function compileHouse0(input,output){
  input=path.resolve(input);output=path.resolve(output);
  assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep)),'Output must be a new directory under project build/');
  assert(!output.startsWith(input+path.sep),'Preserve the original export');
  const lock=JSON.parse(await readFile(path.join(root,'tools/world3d/opengfx-8.0.lock.json'))),pin=lock.files.find(f=>f.path==='ogfx1_base.grf');
  const baseset=path.join(root,lock.source_directory);assert.equal(sha(await readFile(path.join(baseset,pin.path))),pin.sha256,'Pinned OpenGFX GRF');
  const table=await readFile(path.join(root,'src/table/town_land.h'),'utf8');
  const entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M(')).slice(0,4).map(l=>l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',').map(s=>s.trim()));
  const native=entries.map((e,state)=>({state,source_sprite:Number(e[2]),ground_sprite:e[0]==='SPR_FLAT_BARE_LAND'?3924:Number(e[0]),palette:e[3],proposal_phase:[0,2,4,4][state]}));
  assert.deepEqual(native.map(s=>[s.source_sprite,s.ground_sprite]),[[1421,3924],[1422,3924],[1423,3924],[1423,1424]],'House 0 native stages changed: review recipe');
  const images=new Map(),sources=[];
  const records=JSON.parse(await readFile(path.join(input,'sprites.json')));
  for(const [key,hash] of Object.entries(pins)){
    const id=Number(key),record=records.find(s=>s.climate===0&&s.id===id);assert.equal(record?.origin,pin.path);
    const file=`sprites/0/${id}.png`;assert.equal(record.file,file);const bytes=await readFile(path.join(input,file));assert.equal(sha(bytes),hash,`Source PNG ${id}`);
    const image=decodePNG(bytes);images.set(id,image);assert.equal(image.width,record.width);assert.equal(image.height,record.height);
    sources.push({source_sprite:id,source_file:file,sha256:hash,source_rect:[0,0,image.width,image.height],origin:pin.path,license:'GPL-2.0-only',original:bytes});
  }
  const sample=(id,x,y)=>{const p=images.get(id);if(x<0||y<0||x>=p.width||y>=p.height)return null;return [...p.rgba.subarray((y*p.width+x)*4,(y*p.width+x)*4+4)];};
  const stages=buildHouse0Stages(sample),density=40,pageWidth=44,pageHeight=48,texturePages=stages.at(-1).source_materials.map(m=>({...m,source_sprite:Number(m.key.split(':')[0]),texels_per_world_unit:density}));
  const width=(Math.max(...[...images.values()].map(i=>i.width))+2)*scale,sourceHeight=[...images.values()].reduce((n,i)=>n+i.height+2,0)*scale,height=sourceHeight+texturePages.length*(pageHeight+2)*scale;
  const atlas={width,height,rgba:Buffer.alloc(width*height*4)};let top=0;
  for(const source of sources){
    const image=images.get(source.source_sprite);source.atlas_rect=[scale,top+scale,image.width*scale,image.height*scale];
    // One source-pixel gutter, edge-extruded before nearest-neighbour enlargement.
    for(let y=-1;y<=image.height;y++)for(let x=-1;x<=image.width;x++){
      const i=(Math.max(0,Math.min(image.height-1,y))*image.width+Math.max(0,Math.min(image.width-1,x)))*4;
      for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++)image.rgba.copy(atlas.rgba,((top+(y+1)*scale+dy)*width+(x+1)*scale+dx)*4,i,i+4);
    }
    top+=(image.height+2)*scale;
  }
  for(const [index,page] of texturePages.entries()){
    const [sx,sy,w,h]=page.source_rect,left=scale,top=sourceHeight+index*(pageHeight+2)*scale+scale;
    page.atlas_rect=[left,top,pageWidth*scale,pageHeight*scale];page.page_size=[pageWidth,pageHeight];
    for(let y=-1;y<=pageHeight;y++)for(let x=-1;x<=pageWidth;x++){
      const colour=sample(page.source_sprite,sx+Math.max(0,Math.min(pageWidth-1,x))%w,sy+Math.max(0,Math.min(pageHeight-1,y))%h);assert.equal(colour[3],255);
      for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++)atlas.rgba.set(colour,((top+y*scale+dy)*width+left+x*scale+dx)*4);
    }
  }
  const slots=new Map(sources.map(s=>[s.source_sprite,s.atlas_rect])),pages=new Map(texturePages.map(p=>[p.key,p]));
  function bind(model){
    const frames=new Map(model.frame_materials.map(f=>[f.box,f.material]));
    for(const [partIndex,part] of model.parts.entries()){
      part.uv0=part.source_pixels.map(([id,x,y],i)=>{
        const page=partIndex===0?pages.get(frames.get(Math.floor(i/24))):null;
        if(page){
          const position=part.positions[i],n=part.normals[i],u=(Math.abs(n[0])>.5?position[2]:position[0])*density,v=(Math.abs(n[1])>.5?position[2]:1.1-position[1])*density;
          assert(u>=0&&u<pageWidth&&v>=0&&v<pageHeight,'Frame UV outside material page');
          const atlasX=page.atlas_rect[0]+u*scale+.5,atlasY=page.atlas_rect[1]+v*scale+.5,[sx,sy,w,h]=page.source_rect;
          part.source_pixels[i]=[page.source_sprite,sx+Math.floor((atlasX-page.atlas_rect[0])/scale)%w,sy+Math.floor((atlasY-page.atlas_rect[1])/scale)%h];
          return [atlasX/width,atlasY/height];
        }
        assert.equal(sample(id,x,y)?.[3],255,`Opaque source pixel ${id}:${x},${y}`);
        const r=slots.get(id),corner=[[0,1],[1,1],[1,0],[0,0]][i%4];
        return [(r[0]+x*scale+.5+corner[0]*(scale-1))/width,(r[1]+y*scale+.5+corner[1]*(scale-1))/height];
      });
      // Texture owns appearance; white vertex tint proves this is actual UV binding.
      part.colours=part.positions.map(()=>[1,1,1,1]);
    }
    return {...model,texture_file:'atlas.png',unlit:false,preview_elevation:Math.PI/6};
  }
  function bareGround(){
    const m={positions:[],normals:[],uv0:[],colours:[],indices:[],source_pixels:[]};
    const p=[[0,-.012,0],[1,-.012,0],[1,0,0],[0,0,0],[0,-.012,1],[1,-.012,1],[1,0,1],[0,0,1]];
    const faces=[[1,2,6,5],[4,7,3,0],[7,6,2,3],[0,1,5,4],[5,6,7,4],[0,3,2,1]],normals=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
    const top=[[31,0],[62,15],[62,15],[31,0],[1,15],[31,30],[31,30],[1,15]];
    for(let f=0;f<6;f++){const base=m.positions.length;for(const v of faces[f]){m.positions.push(p[v]);m.normals.push(normals[f]);m.source_pixels.push([3924,...(f===2?top[v]:[31,15])]);}for(const i of [0,1,2,0,2,3])m.indices.push(base+i);}
    return m;
  }
  const models=stages.map(s=>bind({...s,parts:[...s.parts,bareGround()]}));
  const paved=structuredClone(stages[0].parts[0]);paved.source_pixels=paved.source_pixels.map(([,x,y])=>[1424,x,y]);
  models.push(bind({...stages[4],parts:[structuredClone(stages[4].parts[0]),paved],stage:3,name:'Hotová budova · dokončený podklad'}));
  const files=models.map((m,i)=>`house-0-${i<5?'phase-'+i:'native-3'}.json`);
  const manifest={schema:1,object:'house-0',version:'OpenGFX 8.0',license:'GPL-2.0-only',source_grf_sha256:pin.sha256,source_table_sha256:sha(Buffer.from(table)),scale,filter:'nearest',atlas:{file:'atlas.png',width,height},sources:sources.map(({original,...s})=>s),surface_mapping:HOUSE0_SOURCE,phases:HOUSE0_PHASES.map((p,i)=>({...p,file:i===4?files[5]:files[i]})),native:native.map((s,i)=>({...s,file:files[[0,2,4,5][i]],name:['Základy','Skelet','Hotová budova · holá zem','Hotová budova · dokončený podklad'][i]})),assumptions:['Seven storeys, roof relief and rear repeats are authored; no unique 3D reconstruction from one view.','Proposal phases 1 and 3 are interpolations, not native simulation states.','Static RGBA snapshot; native palette animation/remaps are not reconstructed.'],acceptance:'CATALOG_ONLY_PENDING_VISUAL_REVIEW'};
  manifest.texture_pages=texturePages;manifest.uv_density=density;manifest.uv_density_scope='Structural frame columns and bands only; original roof/window/source UV retained.';
  await mkdir(output); // Deliberately fails if any previous output already exists.
  await writeFile(path.join(output,'atlas.png'),encodePNG(atlas),{flag:'wx'});
  for(const source of sources){const id=source.source_sprite;await writeFile(path.join(output,`source-${id}.png`),source.original,{flag:'wx'});await writeFile(path.join(output,`source-${id}-8x.png`),encodePNG(upscale(images.get(id),scale)),{flag:'wx'});}
  await copyFile(path.join(baseset,'license.txt'),path.join(output,'LICENSE.txt'));
  await copyFile(path.join(baseset,'readme.txt'),path.join(output,'OpenGFX-README.txt'));
  await writeFile(path.join(output,'house-0.mtl'),'newmtl OpenGFX\nKd 1 1 1\nd 1\nmap_Kd atlas.png\n',{flag:'wx'});
  for(const [i,model] of models.entries()){
    await writeFile(path.join(output,files[i]),JSON.stringify(model)+'\n',{flag:'wx'});
    const lines=['# OpenGFX 8.0 derived voxel study; GPL-2.0-only','mtllib house-0.mtl','usemtl OpenGFX'];let offset=1;
    for(const p of model.parts){
      for(const v of p.positions)lines.push('v '+v.join(' '));
      for(const uv of p.uv0)lines.push(`vt ${uv[0]} ${1-uv[1]}`); // OBJ v grows upward; PNG rows downward.
      for(const n of p.normals)lines.push('vn '+n.join(' '));
      for(let n=0;n<p.indices.length;n+=3)lines.push('f '+p.indices.slice(n,n+3).map(j=>{const k=j+offset;return `${k}/${k}/${k}`;}).join(' '));offset+=p.positions.length;
    }
    await writeFile(path.join(output,files[i].replace('.json','.obj')),lines.join('\n')+'\n',{flag:'wx'});
  }
  await writeFile(path.join(output,'manifest.json'),JSON.stringify(manifest,null,2)+'\n',{flag:'wx'});
  return manifest;
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length!==4){console.error('Usage: node web/object-catalog/compile-house-0.mjs <native-export> <new-build-output>');process.exitCode=1;}
  else{const manifest=await compileHouse0(process.argv[2],process.argv[3]);console.log(`PASS: ${manifest.sources.length} pinned sources, ${manifest.atlas.width}x${manifest.atlas.height} 8x atlas, 6 UV voxel models / OBJ+MTL, native 0-3 + proposal 0-4.`);}
}
