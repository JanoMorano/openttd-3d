// GPL-2.0-only. Separate house-1 manual recipe; preserves the original catalog.
import {readFile,writeFile,mkdir,copyFile} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG,upscale} from './png-rgba.mjs';
import {buildHouse1Stages,HOUSE1_PHASES} from './house-1-geometry.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url)),sha=b=>createHash('sha256').update(b).digest('hex'),scale=8;
const pins={1426:'167c5bab48e6fa601b223d11af54b7e855f7a22ff4ee64aed09d7f3f90f78956',1427:'1e34d1d1f405d2094c2769c47d98adcb594309d4626cc25aa47432b8d0ed615f',1428:'a663463c4ff1a79dbbcc0c4ee482deef17276f113674af281ab2659910f1ca01',1429:'f041e3fe1d0612002e2f76c112c1b1bd6b3d9799bb537bff6c88a615a1ae30b6',3924:'45e066014b791228b8af0fa7640cabdb42fc2254dcbb375a5cd9d46d6021a670'};
export async function compileHouse1(input,output){
  input=path.resolve(input);output=path.resolve(output);assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep))&&!output.startsWith(input+path.sep),'New output under project build/ outside the original export');
  const lock=JSON.parse(await readFile(path.join(root,'tools/world3d/opengfx-8.0.lock.json'))),pin=lock.files.find(p=>p.path==='ogfx1_base.grf'),baseset=path.join(root,lock.source_directory);
  assert.equal(sha(await readFile(path.join(baseset,pin.path))),pin.sha256);
  const table=await readFile(path.join(root,'src/table/town_land.h'),'utf8'),entries=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M(')).slice(16,20).map(l=>l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',').map(s=>s.trim()));
  const native=entries.map((e,state)=>({state,source_sprite:Number(e[2]),ground_sprite:e[0]==='SPR_FLAT_BARE_LAND'?3924:Number(e[0]),palette:e[3]}));
  assert.deepEqual(native.map(s=>[s.source_sprite,s.ground_sprite]),[[1426,3924],[1427,3924],[1428,3924],[1428,1429]],'Native house-1 mapping changed');
  const records=JSON.parse(await readFile(path.join(input,'sprites.json'))),images=new Map(),sources=[];
  for(const [key,hash] of Object.entries(pins)){
    const id=Number(key),record=records.find(s=>s.climate===0&&s.id===id),file=`sprites/0/${id}.png`;assert.equal(record?.file,file);assert.equal(record.origin,pin.path);
    const bytes=await readFile(path.join(input,file));assert.equal(sha(bytes),hash,'Pinned source '+id);const image=decodePNG(bytes);images.set(id,image);
    assert.equal(image.width,record.width);assert.equal(image.height,record.height);sources.push({source_sprite:id,source_file:file,sha256:hash,source_rect:[0,0,image.width,image.height],origin:pin.path,version:lock.version,license:'GPL-2.0-only',bytes});
  }
  const sample=(id,x,y)=>{const p=images.get(id);return [...p.rgba.subarray((y*p.width+x)*4,(y*p.width+x+1)*4)];};
  // Author material regions, never geometry. Keep each copied texel's source coordinate.
  function patch(id,rect,kind){
    const [left,top,w,h]=rect,valid=[];
    const accepts=c=>c[3]===255&&(kind==='cream'?c[0]>=150&&c[1]>=130&&c[2]>=80&&c[0]>=c[1]*.95&&c[1]>c[2]*1.13:kind==='brick'?c[0]>=120&&c[0]>c[1]*1.16&&c[0]>c[2]*1.22:kind==='glass'?c[2]>c[0]*1.03&&c[2]>=c[1]*.95:kind==='roof'||kind==='slab'?Math.max(...c.slice(0,3))-Math.min(...c.slice(0,3))<22&&c[0]>=(kind==='slab'?40:85)&&c[0]<=160:true);
    for(let y=top;y<top+h;y++)for(let x=left;x<left+w;x++)if(accepts(sample(id,x,y)))valid.push([x,y]);
    assert(valid.length,'Opaque material region '+id+':'+kind);
    const source_pixel_map=[];
    for(let y=top;y<top+h;y++)for(let x=left;x<left+w;x++){
      const nearest=accepts(sample(id,x,y))?[x,y]:valid.reduce((best,p)=>(p[0]-x)**2+(p[1]-y)**2<(best[0]-x)**2+(best[1]-y)**2?p:best,valid[0]);source_pixel_map.push(nearest);
    }
    return {source_sprite:id,source_rect:rect,surface:kind,source_pixel_map,adaptation:'Window, background and other-material pixels replaced by the nearest matching opaque pixel within the same source rect; no new RGBA colours. Region repeated at constant world UV density.'};
  }
  const materials={foundation:patch(1426,[3,13,57,21],'brick'),frame:patch(1427,[3,22,24,39],'cream'),cream:patch(1428,[3,27,12,40],'cream'),brick:patch(1428,[35,61,14,17],'brick'),glass:patch(1428,[34,59,10,13],'glass'),roof:patch(1428,[14,7,20,15],'roof'),slab:patch(1427,[8,7,31,13],'slab')};
  materials['foundation-frame']=patch(1426,[3,2,37,25],'cream');materials['construction-brick']=patch(1427,[33,43,25,30],'brick');materials['construction-glass']=patch(1427,[35,49,25,25],'glass');materials['slab-finished']=patch(1428,[14,7,20,15],'roof');
  const pages={...materials,'ground-3924':patch(3924,[20,10,16,10],'ground'),'ground-1429':patch(1429,[20,10,24,14],'roof')};
  const density=40,pageWidth=44,pageHeight=64,pitchX=(pageWidth+2)*scale,pitchY=(pageHeight+2)*scale;
  const width=sources.reduce((n,s)=>n+images.get(s.source_sprite).width+2,0)*scale,sourceHeight=(Math.max(...[...images.values()].map(p=>p.height))+2)*scale,columns=Math.floor(width/pitchX),height=sourceHeight+Math.ceil(Object.keys(pages).length/columns)*pitchY;
  const atlas={width,height,rgba:Buffer.alloc(width*height*4)};
  function blit(w,h,left,top,pixel){for(let y=-1;y<=h;y++)for(let x=-1;x<=w;x++){
    const c=pixel(Math.max(0,Math.min(w-1,x)),Math.max(0,Math.min(h-1,y)));
    for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++)atlas.rgba.set(c,((top+y*scale+dy)*width+left+x*scale+dx)*4);
  }}
  let left=scale;
  for(const source of sources){const p=images.get(source.source_sprite);source.atlas_rect=[left,scale,p.width*scale,p.height*scale];blit(p.width,p.height,left,scale,(x,y)=>sample(source.source_sprite,x,y));left+=(p.width+2)*scale;}
  const texturePages=[];
  for(const [i,[material,p]] of Object.entries(pages).entries()){
    const x=(i%columns)*pitchX+scale,y=sourceHeight+Math.floor(i/columns)*pitchY+scale;
    p.atlas_rect=[x,y,pageWidth*scale,pageHeight*scale];p.page_size=[pageWidth,pageHeight];p.texels_per_world_unit=density;
    blit(pageWidth,pageHeight,x,y,(u,v)=>{const [sx,sy]=p.source_pixel_map[(v%p.source_rect[3])*p.source_rect[2]+u%p.source_rect[2]];return sample(p.source_sprite,sx,sy);});
    texturePages.push({material,...p});
  }
  function ground(id){const p=[[0,-.012,0],[1,-.012,0],[1,0,0],[0,0,0],[0,-.012,1],[1,-.012,1],[1,0,1],[0,0,1]],faces=[[1,2,6,5],[4,7,3,0],[7,6,2,3],[0,1,5,4],[5,6,7,4],[0,3,2,1]],ns=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]],m={positions:[],normals:[],source_pixels:[],indices:[],colours:[]};
    for(let f=0;f<6;f++){const offset=m.positions.length;for(const v of faces[f]){m.positions.push(p[v]);m.normals.push(ns[f]);m.source_pixels.push([id,31,Math.floor(images.get(id).height/2)]);m.colours.push([1,1,1,1]);}for(const i of [0,1,2,0,2,3])m.indices.push(offset+i);}return m;}
  const stages=buildHouse1Stages(materials),models=stages.map(s=>({...s,parts:[s.parts[0],ground(3924)]}));models.push({...structuredClone(stages[4]),parts:[structuredClone(stages[4].parts[0]),ground(1429)]});
  for(const model of models){for(const [partIndex,p] of model.parts.entries())p.uv0=p.positions.map((v,i)=>{
    const material=partIndex===0?model.modules[Math.floor(i/24)].material:'ground-'+p.source_pixels[i][0],page=pages[material],n=p.normals[i];
    const u=(Math.abs(n[0])>.5?v[2]:v[0])*density,t=(Math.abs(n[1])>.5?v[2]:1.5-v[1])*density;
    assert(u>=0&&u+.5<pageWidth&&t>=0&&t+.5<pageHeight,'UV outside material page');
    const atlasX=Math.floor(page.atlas_rect[0]+(u+.5)*scale)+.5,atlasY=Math.floor(page.atlas_rect[1]+(t+.5)*scale)+.5;
    const x=Math.floor((atlasX-page.atlas_rect[0])/scale)%page.source_rect[2],y=Math.floor((atlasY-page.atlas_rect[1])/scale)%page.source_rect[3],[sx,sy]=page.source_pixel_map[y*page.source_rect[2]+x];
    p.source_pixels[i]=[page.source_sprite,sx,sy];assert.equal(sample(page.source_sprite,sx,sy)[3],255);
    return [atlasX/width,atlasY/height];
  });model.texture_file='atlas.png';}
  const files=models.map((m,i)=>`house-1-${i<5?'phase-'+i:'native-3'}.json`),manifest={schema:1,object:'house-1',version:'OpenGFX 8.0',license:'GPL-2.0-only',source_grf_sha256:pin.sha256,source_table_sha256:sha(Buffer.from(table)),primary_sprite:1428,reference_sprites:[{id:1426,title:'Základy'},{id:1427,title:'Skelet a nižší zdivo'},{id:1428,title:'Hotová budova'}],atlas:{file:'atlas.png',width,height},scale,filter:'nearest',sources:sources.map(({bytes,...s})=>s),materials,phases:HOUSE1_PHASES.map((p,i)=>({...p,file:i===4?files[5]:files[i]})),native:native.map((s,i)=>({...s,file:files[[0,2,4,5][i]],name:['Základy','Skelet a nižší zdivo','Hotovo · holý podklad','Hotovo · dokončený podklad'][i]})),assumptions:['Manually authored eight-storey pale block and four-storey red wing; floor count, roof relief and hidden surfaces are an interpretation, not unique reconstruction.','Rear facades reuse the documented source materials. Roofs are broad voxel steps, not smooth slopes.','Proposal phases 1 and 3 are presentation-only interpolations; native states remain 0–3.','Static RGBA, not palette/recolour animation. Nearest 8x adds no source detail.'],acceptance:'CATALOG_ONLY_PENDING_VISUAL_REVIEW'};
  await mkdir(output);await writeFile(path.join(output,'atlas.png'),encodePNG(atlas),{flag:'wx'});
  manifest.texture_pages=texturePages;manifest.uv_density=density;
  for(const s of sources){await writeFile(path.join(output,`source-${s.source_sprite}.png`),s.bytes,{flag:'wx'});await writeFile(path.join(output,`source-${s.source_sprite}-8x.png`),encodePNG(upscale(images.get(s.source_sprite),8)),{flag:'wx'});}
  await copyFile(path.join(baseset,'license.txt'),path.join(output,'LICENSE.txt'));await copyFile(path.join(baseset,'readme.txt'),path.join(output,'OpenGFX-README.txt'));
  await writeFile(path.join(output,'house-1.mtl'),'newmtl OpenGFX\nKd 1 1 1\nd 1\nmap_Kd atlas.png\n',{flag:'wx'});
  for(const [i,model] of models.entries()){
    await writeFile(path.join(output,files[i]),JSON.stringify(model)+'\n',{flag:'wx'});const lines=['# OpenGFX 8.0 derived manual study; GPL-2.0-only','mtllib house-1.mtl','usemtl OpenGFX'];let offset=1;
    for(const p of model.parts){for(const v of p.positions)lines.push('v '+v.join(' '));for(const uv of p.uv0)lines.push(`vt ${uv[0]} ${1-uv[1]}`);for(const n of p.normals)lines.push('vn '+n.join(' '));for(let j=0;j<p.indices.length;j+=3)lines.push('f '+p.indices.slice(j,j+3).map(k=>{const v=k+offset;return `${v}/${v}/${v}`;}).join(' '));offset+=p.positions.length;}
    await writeFile(path.join(output,files[i].replace('.json','.obj')),lines.join('\n')+'\n',{flag:'wx'});
  }
  await writeFile(path.join(output,'manifest.json'),JSON.stringify(manifest,null,2)+'\n',{flag:'wx'});return manifest;
}
if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  assert.equal(process.argv.length,4,'Usage: node web/object-catalog/compile-house-1.mjs <native-export> <new-build-output>');const m=await compileHouse1(process.argv[2],process.argv[3]);console.log('PASS house-1: '+m.native.length+' native / '+m.phases.length+' proposal stages; atlas '+m.atlas.width+'x'+m.atlas.height);
}
