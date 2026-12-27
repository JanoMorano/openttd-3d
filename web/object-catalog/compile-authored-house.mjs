// GPL-2.0-only. Actual OpenGFX source pixels on individually authored volumes.
import {readFile,writeFile,mkdir,copyFile} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG,upscale} from './png-rgba.mjs';
import {authoredMesh} from './authored-mesh.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url)),sha=b=>createHash('sha256').update(b).digest('hex'),scale=8,density=40;
export async function compileAuthoredHouse(input,output,id){
  assert(Number.isInteger(id)&&id>=2&&id<=45);input=path.resolve(input);output=path.resolve(output);
  assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep))&&!output.startsWith(input+path.sep));
  // Refuse overwrite before doing expensive material work.
  await mkdir(output);
  const lock=JSON.parse(await readFile(path.join(root,'tools/world3d/opengfx-8.0.lock.json'))),pins=JSON.parse(await readFile(new URL('./authored-house-sources.json',import.meta.url)))[id],pin=lock.files.find(f=>f.path==='ogfx1_base.grf');
  assert.equal(sha(await readFile(path.join(root,lock.source_directory,pin.path))),pin.sha256);
  const table=await readFile(path.join(root,'src/table/town_land.h'),'utf8');
  const rows=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M('));
  const entriesFor=house=>rows.slice(house*16,house*16+4).map(l=>l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',').map(s=>s.trim()));
  const entries=entriesFor(id);
  const groundConstants={SPR_FLAT_BARE_LAND:3924,SPR_CONCRETE_GROUND:1420,SPR_FLAT_GRASS_TILE:3981,SPR_GRND_STADIUM_N:1479,SPR_GRND_STADIUM_E:1480,SPR_GRND_STADIUM_W:1481,SPR_GRND_STADIUM_S:1482},number=s=>groundConstants[s]??Number(s);
  const native=entries.map((e,state)=>({state,source_sprite:number(e[2]),ground_sprite:number(e[0]),palette:e[3]}));assert(native.every(s=>Number.isFinite(s.source_sprite)&&Number.isFinite(s.ground_sprite)));
  const records=JSON.parse(await readFile(path.join(input,'sprites.json'))),images=new Map(),sources=[];
  for(const s of pins.sources){
    const record=records.find(r=>r.climate===pins.climate&&r.id===s.id);assert.equal(record?.file,s.file);assert.equal(record.origin,s.origin);
    const bytes=await readFile(path.join(input,s.file));assert.equal(sha(bytes),s.sha256,'Pinned source '+s.id);
    const image=decodePNG(bytes);assert.equal(image.width,record.width);assert.equal(image.height,record.height);images.set(s.id,image);sources.push({source_sprite:s.id,source_file:s.file,sha256:s.sha256,origin:s.origin,version:lock.version,license:'GPL-2.0-only',source_rect:[0,0,image.width,image.height],bytes});
  }
  const sample=(id,x,y)=>{const p=images.get(id);return [...p.rgba.subarray((y*p.width+x)*4,(y*p.width+x+1)*4)];};
  const pages={};
  const sourceFor=(source,role)=>pins.material_sources?.[role]??pins.material_source_aliases?.[source]??source;
  function patch(source,role){
    const image=images.get(source);let valid=[];
    const kind=pins.materials?.[role],isRoof=role==='roof'||role==='snow'||role==='redroof',isBody=['wall','trim','glass','brick','cream','white'].includes(role),left=role==='trim'?Math.floor(image.width*.53):Math.floor(image.width*.12),top=isRoof?0:isBody?Math.floor(image.height*.40):0;
    const rect=pins.material_rects?.[role]?[...pins.material_rects[role]]:['ground','foundation','dark','slab','leaf','redleaf','grass','water','wood','blue'].includes(role)?[0,0,image.width,image.height]:[left,top,Math.max(1,Math.floor(image.width*(role==='trim'?.38:.65))),Math.max(1,Math.ceil(image.height*(isRoof?.35:.53)))];
    rect[2]=Math.min(rect[2],image.width-rect[0]);rect[3]=Math.min(rect[3],image.height-rect[1]);
    const [rx,ry,rw,rh]=rect;
    const accepts=c=>{
      const [r,g,b,a]=c,range=Math.max(r,g,b)-Math.min(r,g,b);if(a!==255)return false;
      if(kind==='opaque')return true;
      if(kind==='stone')return range<30&&r>=60&&r<=200;
      if(kind==='cream')return r>130&&r>=g*.98&&g>b*1.1;
      if(kind==='brick'||kind==='roof-red')return r>g*1.17&&r>b*1.2&&r>=80&&r<=225;
      if(kind==='roof-dark')return range<30&&r>=25&&r<=110;
      if(kind==='white')return Math.min(r,g,b)>=150&&range<50;
      if(kind==='water')return b>r*1.1&&b>=g*.95&&b>65;
      if(kind==='wood')return r>g*1.12&&g>=b*.9&&r>45&&r<155;
      if(kind==='leaf'||kind==='grass')return g>r*1.1&&g>b*1.05&&g>35;
      if(kind==='redleaf')return r>g*1.2&&r>b*1.4&&r>65;
      if(role==='glass')return b>r*1.05&&b>=g*.95;
      if(role==='dark')return Math.max(r,g,b)<85;
      if(role==='snow')return Math.min(r,g,b)>175&&range<35;
      if(role==='ground')return true;
      if(role==='roof')return [2,6].includes(id)?r>g*1.15&&g>b*1.1&&r>85:range<30&&r>=25&&r<=110;
      if(role==='wall'||role==='foundation')return [4,5].includes(id)?range<26&&r>=70&&r<=165:id===9?r>g*.98&&g>b*1.08&&r>90:r>g*1.15&&r>b*1.2&&r>90;
      return range<32&&r>=90&&r<=195||r>g*.98&&g>b*1.15&&r>130;
    };
    for(let y=ry;y<ry+rh;y++)for(let x=rx;x<rx+rw;x++)if(accepts(sample(source,x,y)))valid.push([x,y]);
    // Early construction sprites need not contain glass, snow or finished plaster.
    // Their unused role pages retain existing opaque pixels, never invented colours.
    const fallback=!valid.length;if(fallback)for(let y=ry;y<ry+rh;y++)for(let x=rx;x<rx+rw;x++)if(sample(source,x,y)[3]===255)valid.push([x,y]);
    assert(valid.length,'No opaque source pixels');
    if(role!=='ground'&&valid.length>8){
      const median=[0,1,2].map(k=>valid.map(([x,y])=>sample(source,x,y)[k]).sort((a,b)=>a-b)[Math.floor(valid.length/2)]),coherent=valid.filter(([x,y])=>sample(source,x,y).slice(0,3).every((c,k)=>Math.abs(c-median[k])<=35));
      if(coherent.length>=8)valid=coherent;
    }
    const source_pixel_map=[];
    for(let y=ry;y<ry+rh;y++)for(let x=rx;x<rx+rw;x++)source_pixel_map.push(valid.reduce((best,p)=>(p[0]-x)**2+(p[1]-y)**2<(best[0]-x)**2+(best[1]-y)**2?p:best,valid[0]));
    const p={source_sprite:source,source_rect:rect,surface:role,source_pixel_map,fallback_opaque:fallback,adaptation:'Repeat an isolated source roof/body material region at 40 texels/world unit. Nearest eligible opaque pixel within the same region, restricted to the material median +/-35 per RGB channel when at least eight pixels remain; no new RGBA colours.'};
    pages[source+'-'+role]=p;return p;
  }
  const mod=await import('./house-'+id+'-geometry.mjs'),phaseInfo=mod['HOUSE'+id+'_PHASES'],build=mod['buildHouse'+id+'Stages'];
  const nativeSources=native.map(s=>s.source_sprite).filter(Boolean),final=nativeSources.at(-1)??mod['HOUSE'+id+'_PHASE_SOURCES']?.at(-1);
  const phaseSources=mod['HOUSE'+id+'_PHASE_SOURCES']||(id===9?[final,final,final,final,final]:[native[0].source_sprite||native[1].source_sprite||final,native[1].source_sprite||final,native[1].source_sprite||final,final,final]);
  const stageModels=[];
  for(let stage=0;stage<5;stage++){
    const source=phaseSources[stage],image=images.get(source),materials=Object.fromEntries(['foundation','wall','trim','glass','roof','slab','dark','snow',...Object.keys(pins.materials||{})].map(role=>[role,{source_sprite:source,source_rect:[0,0,image.width,image.height]}]));
    const model=build(materials)[stage];
    const roles=new Set(model.modules.flatMap(m=>[m.material,...(m.faceMaterials??[]).filter(Boolean)]));
    for(const role of roles){const actual=sourceFor(source,role);if(!pages[actual+'-'+role])patch(actual,role);}
    stageModels.push(model);
  }
  const groundModels=new Map();
  for(const source of new Set(native.map(s=>s.ground_sprite))){
    const material=patch(source,'ground'),bounds=stageModels[4].preview_bounds,{box,finish}=authoredMesh({ground:material},bounds);
    box(0,-.012,0,bounds[1][0],0,bounds[1][2],'ground','ground');groundModels.set(source,finish(0,'ground').parts[0]);
  }
  const models=stageModels.map((m,i)=>({...structuredClone(m),parts:[structuredClone(m.parts[0]),structuredClone(groundModels.get(id===9&&i>0?native[1].ground_sprite:native[0].ground_sprite))],material_source:phaseSources[i]}));
  const nativeStages=mod['HOUSE'+id+'_NATIVE_STAGES']||(id===9?[0,0,4,4]:[0,2,4,4]);
  for(const [i,state] of native.entries()){
    const stage=nativeStages[i],m=structuredClone(stageModels[stage]);
    if(!state.source_sprite)assert(m.modules.every(b=>pins.root_object&&b.kind.startsWith('field-')),'Native state without an aboveground sprite must remain empty');
    else{assert.equal(phaseSources[stage],state.source_sprite,'Native state must retain its own source');if(state.source_sprite===final)assert.equal(stage,4,'Finished native source requires completed geometry');}
    models.push({...m,parts:[m.parts[0],structuredClone(groundModels.get(state.ground_sprite))],material_source:phaseSources[stage],native_state:i});
  }
  const hotel=id===7||id===8;
  const projections=new Map();
  let tiles,tileEntries;
  if(hotel){
    const {joinSprites}=await import('./sprite-trace-export.mjs');
    const {houses}=JSON.parse(await readFile(path.join(root,'assets/world3d/v2/structures/towns.vox.json')));
    tiles=houses.filter(house=>house.root===7).map(({id,part:[z,x]})=>({id,x:16*x,z:16*z}));
    tileEntries=tiles.map(tile=>entriesFor(tile.id));
    for(const state of native){
      if(projections.has(state.source_sprite))continue;
      const layers=tiles.map(({x,z},i)=>{
        const id=number(tileEntries[i][state.state][2]),meta=records.find(s=>s.id===id&&s.climate===pins.climate);
        return {sprite:{...images.get(id),id,meta},dx:2*(x-z),dy:x+z};
      });
      projections.set(state.source_sprite,joinSprites(layers));
    }
  }
  const sourceImages=[...images.values(),...projections.values()];
  const bounds=stageModels[4].preview_bounds,pageWidth=Math.ceil(Math.max(bounds[1][0],bounds[1][2])*density)+3,pageHeight=Math.ceil(Math.max(bounds[1][1],bounds[1][2])*density)+5,ceiling=Math.ceil(bounds[1][1]*density)/density;
  const pitchX=(pageWidth+2)*scale,pitchY=(pageHeight+2)*scale,columns=8,width=Math.max(pitchX*columns,sourceImages.reduce((n,image)=>n+image.width+2,0)*scale),sourceHeight=(Math.max(...sourceImages.map(p=>p.height))+2)*scale,height=sourceHeight+Math.ceil(Object.keys(pages).length/columns)*pitchY;
  let atlas={width,height,rgba:Buffer.alloc(width*height*4)};
  function blit(w,h,left,top,pixel){for(let y=-1;y<=h;y++)for(let x=-1;x<=w;x++){const c=pixel(Math.max(0,Math.min(w-1,x)),Math.max(0,Math.min(h-1,y)));for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++)atlas.rgba.set(c,((top+y*scale+dy)*width+left+x*scale+dx)*4);}}
  let left=scale;for(const s of sources){const p=images.get(s.source_sprite);s.atlas_rect=[left,scale,p.width*scale,p.height*scale];blit(p.width,p.height,left,scale,(x,y)=>sample(s.source_sprite,x,y));left+=(p.width+2)*scale;}
  for(const p of projections.values()){
    p.atlas_rect=[left,scale,p.width*scale,p.height*scale];
    blit(p.width,p.height,left,scale,(x,y)=>p.rgba.subarray((y*p.width+x)*4,(y*p.width+x+1)*4));
    left+=(p.width+2)*scale;
  }
  for(const [i,p] of Object.values(pages).entries()){const x=i%columns*pitchX+scale,y=sourceHeight+Math.floor(i/columns)*pitchY+scale;p.atlas_rect=[x,y,pageWidth*scale,pageHeight*scale];p.page_size=[pageWidth,pageHeight];p.texels_per_world_unit=density;blit(pageWidth,pageHeight,x,y,(u,v)=>{const [sx,sy]=p.source_pixel_map[v%p.source_rect[3]*p.source_rect[2]+u%p.source_rect[2]];return sample(p.source_sprite,sx,sy);});}
  const projectFaces=hotel||pins.project_visible_faces
    ?(await import('./project-authored-faces.mjs')).projectAuthoredFaces:null;
  for(const model of models){
    for(const [partIndex,p] of model.parts.entries())p.uv0=p.positions.map((v,i)=>{
      const module=partIndex===0?model.modules[Math.floor(i/24)]:null;
      const role=module?(module.faceMaterials?.[Math.floor(i/4)%6]??module.material):'ground';
      const source=module?sourceFor(model.material_source,role):p.source_pixels[i][0],page=pages[source+'-'+role],n=p.normals[i];
      // A sloping face may have two components above .5. Choose one projection plane.
      const axis=n.map(Math.abs).reduce((best,value,k)=>value>Math.abs(n[best])?k:best,0),u=(axis===0?v[2]:v[0])*density,t=(axis===1?v[2]:ceiling-v[1])*density;
      assert(u>=0&&u+.5<pageWidth&&t>=0&&t+.5<pageHeight,'UV outside material page');
      const atlasX=Math.floor(page.atlas_rect[0]+(u+.5)*scale)+.5,atlasY=Math.floor(page.atlas_rect[1]+(t+.5)*scale)+.5,x=Math.floor((atlasX-page.atlas_rect[0])/scale)%page.source_rect[2],y=Math.floor((atlasY-page.atlas_rect[1])/scale)%page.source_rect[3],[sx,sy]=page.source_pixel_map[y*page.source_rect[2]+x];p.source_pixels[i]=[source,sx,sy];return [atlasX/width,atlasY/height];
    });
    if(projectFaces){
      const id=model.material_source,projection=projections.get(id);
      if(projection)model.projected_source_faces=projectFaces(model.parts[0],projection,projection.meta.offset,projection.atlas_rect,scale,atlas);
      else {
        const source=sources.find(entry=>entry.source_sprite===id),record=records.find(entry=>entry.id===id&&entry.climate===pins.climate);
        model.projected_source_faces=projectFaces(model.parts[0],{...images.get(id),id},record.offset,source.atlas_rect,scale,atlas);
      }
    }
    for(const [rear,front] of model.rear_window_faces??[]){
      const part=model.parts[0];
      for(const [i,index] of rear.entries()){
        part.uv0[index]=part.uv0[front[i]];
        part.source_pixels[index]=part.source_pixels[front[i]];
      }
    }
    model.texture_file='atlas.png';
  }
  if(id===17){
    const {bakePartiallyExposedFaces}=await import('./project-authored-faces.mjs');
    atlas=bakePartiallyExposedFaces(models,atlas,id=>({
      ...images.get(id),id,materialTop:sourceHeight,offset:records.find(s=>s.id===id&&s.climate===pins.climate).offset,
    }));
    for(const model of models)mod.mirrorHouse17Rear(model);
  }
  const files=models.map((m,i)=>'house-'+id+'-'+(i<5?'phase-'+i:'native-'+(i-5))+'.json'),manifest={schema:1,object:'house-'+id,...([7,8].includes(id)?{root_object:'house-7',footprint:[1,2]}:pins.root_object?{root_object:pins.root_object,footprint:pins.footprint}:{}),version:'OpenGFX 8.0',license:'GPL-2.0-only',source_grf_sha256:pin.sha256,source_table_sha256:sha(Buffer.from(table)),primary_sprite:final,reference_sprites:pins.sources.filter(s=>![3924,1420,1433,1437,1447,4407,...native.map(n=>n.ground_sprite)].includes(s.id)).map(s=>({id:s.id,climate:pins.climate,title:'Původní sprite'})),atlas:{file:'atlas.png',width,height:atlas.height},scale,filter:'nearest',sources:sources.map(({bytes,...s})=>s),uv_density:density,texture_pages:Object.entries(pages).map(([material,p])=>({material,...p})),phases:phaseInfo.map((p,i)=>({...p,file:files[i]})),native:native.map((s,i)=>({...s,file:files[5+i],name:id>=10?phaseInfo[nativeStages[i]].name+(i===3?' · dokončený podklad':''):['Základy / pozemek','Nosná konstrukce / připravený podklad','Hotovo · holý podklad','Hotovo · dokončený podklad'][i]})),assumptions:['Individually authored volumetric interpretation; hidden surfaces, floor heights and roof relief are not uniquely recoverable from a source sprite.','Proposal phases 1 and 3 are authored intermediate presentations, not additional native sprites. Statue phases 2 and 3 are presentation-only.','Material pages copy actual source pixels, isolate material colours and repeat at constant density; this is not a pixel-exact sprite projection.','Static RGBA, no palette animation. Nearest 8x adds no new image detail.',...(id===6?['Alternative townhouse orientation sprites 1502/1504/1506 are references; the model authors the primary 1444/1445/1446 orientation.']:[]),...([7,8].includes(id)?['Both hotel rows show the same complete 1x2 building. Root and second-tile native sprites remain separately documented.']:[])],acceptance:'CATALOG_ONLY_PENDING_VISUAL_REVIEW'};
  if(hotel){
    manifest.tiles=tiles;
    for(const state of manifest.native)state.tile_sprites=tiles.map((tile,index)=>({
      house:tile.id,source_sprite:number(tileEntries[index][state.state][2]),
    }));
    manifest.projection_pages=[...projections.values()].map(p=>({atlas_rect:p.atlas_rect,
      source_sprites:p.layers.map(layer=>layer.sprite.id),offset:p.meta.offset}));
  }
  await writeFile(path.join(output,'atlas.png'),encodePNG(atlas),{flag:'wx'});
  for(const s of sources){await writeFile(path.join(output,'source-'+s.source_sprite+'.png'),s.bytes,{flag:'wx'});await writeFile(path.join(output,'source-'+s.source_sprite+'-8x.png'),encodePNG(upscale(images.get(s.source_sprite),8)),{flag:'wx'});}
  for(const name of ['license.txt','readme.txt'])await copyFile(path.join(root,lock.source_directory,name),path.join(output,name==='license.txt'?'LICENSE.txt':'OpenGFX-README.txt'));
  await writeFile(path.join(output,'house-'+id+'.mtl'),'newmtl OpenGFX\nKd 1 1 1\nd 1\nmap_Kd atlas.png\n',{flag:'wx'});
  for(const [i,m] of models.entries()){
    await writeFile(path.join(output,files[i]),JSON.stringify(m)+'\n',{flag:'wx'});const lines=['# OpenGFX 8.0 derived manual study; GPL-2.0-only','mtllib house-'+id+'.mtl','usemtl OpenGFX'];let offset=1;
    for(const p of m.parts){for(const v of p.positions)lines.push('v '+v.join(' '));for(const uv of p.uv0)lines.push('vt '+uv[0]+' '+(1-uv[1]));for(const n of p.normals)lines.push('vn '+n.join(' '));for(let j=0;j<p.indices.length;j+=3)lines.push('f '+p.indices.slice(j,j+3).map(k=>{const v=k+offset;return v+'/'+v+'/'+v;}).join(' '));offset+=p.positions.length;}
    await writeFile(path.join(output,files[i].replace('.json','.obj')),lines.join('\n')+'\n',{flag:'wx'});
  }
  await writeFile(path.join(output,'manifest.json'),JSON.stringify(manifest,null,2)+'\n',{flag:'wx'});return manifest;
}
