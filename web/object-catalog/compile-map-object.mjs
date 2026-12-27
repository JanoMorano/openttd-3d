// GPL-2.0-only. Catalog export for individually traced scenery models.
import assert from 'node:assert/strict';
import {readFile,writeFile} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {assembleAirportLayout} from './airport-layout-export.mjs';
import {composedIndustry,composeIndustry} from './industry-layouts.mjs';
import {cutTile} from './cut-tile.mjs';
import {voxelParticle} from './particle-volume.mjs';
import {groundShadow} from './projected-shadow.mjs';
import {modelBounds} from './assembly-model.js';

const spriteIds=recipe=>recipe.sources??[...(recipe.tiles??[recipe]).flatMap(tile=>[tile.ground,tile.sprite]),
  ...(recipe.components??[]).flatMap(part=>part.layers?part.layers.map(([id])=>id):[part.sprite]),
  ...(recipe.groundOverlays??[]).map(([id])=>id)].filter(Boolean);

// Tiles repeat across layouts and scenes across their tiles; build each once.
const built=new Map();

export async function compileMapObject(input,output,row,lock,{airportTiles=output}={}){
  const trace=composedIndustry(row.id);
  assert(trace&&row.category===(trace.category??8)&&[0,1,2,3].includes(row.climate),'Unsupported object '+row.id);
  if(trace.empty){
    assert(row.source_status==='none'&&!row.sprites.length,'Reserved row unexpectedly has a sprite '+row.id);
    return {...row,name:trace.name,status:'empty',variants:[],approved:false,
      href:'/object-study.html?id='+encodeURIComponent(row.id)};
  }
  const climate=trace.sourceClimate??row.climate;
  const localSprites=climate===row.climate?row.sprites:[];
  const missing=[...new Set([
    ...row.sprites.filter(sprite=>sprite.climate!==climate).map(sprite=>sprite.id),
    ...(trace.sourceSprites??trace.extraSprites??[]).filter(id=>!localSprites.some(sprite=>sprite.id===id)),
  ])];
  if(missing.length){
    const records=JSON.parse(await readFile(path.join(input,'sprites.json')));
    const extras=missing.map(id=>records.find(sprite=>sprite.id===id&&sprite.climate===climate));
    assert(extras.every(Boolean),'Missing additional native sprites for '+row.id);
    row={...row,climate,sprites:[...localSprites,...extras]};
  }
  if(trace.sourceSprites){
    row={...row,sprites:trace.sourceSprites.map(id=>row.sprites.find(sprite=>sprite.id===id))};
  }
  // Frames may show the object in another climate, where the same numbers are other drawings.
  const others=(trace.frames??[]).filter(f=>f.sourceClimate!==undefined&&f.sourceClimate!==row.climate);
  if(others.length){
    const records=JSON.parse(await readFile(path.join(input,'sprites.json'))),wanted=new Set(others.flatMap(f=>f.sources.map(id=>`${f.sourceClimate}:${id}`)));
    row={...row,sprites:[...row.sprites,...records.filter(s=>wanted.has(`${s.climate}:${s.id}`))]};
  }
  const sprites=new Map(),sourcePatches=new Map(),variants=[];
  let climateNow=row.climate;
  async function loadSource(id){
    if(sprites.get(id)?.meta.climate===climateNow)return;
    const meta=row.sprites.find(s=>s.id===id&&s.climate===climateNow);
    assert(meta&&meta.file===`sprites/${climateNow}/${id}.png`&&lock.files.some(pin=>pin.path===meta.origin),'Unexpected sprite provenance '+id);
    const bytes=await readFile(path.join(input,meta.file)),image=decodePNG(bytes);
    assert.deepEqual([image.width,image.height],[meta.width,meta.height]);
    sprites.set(id,{...image,meta,id});
    sourcePatches.set(id,{source_sprite:id,source_file:meta.file,origin:meta.origin,
      sha256:createHash('sha256').update(bytes).digest('hex'),source_rect:[0,0,image.width,image.height]});
  }
  const {traceMapObject,textureMaterialObject,slopedGroundObject}=await import('./sprite-trace-export.mjs');
  const layouts=trace.airportLayout===undefined?null:JSON.parse(await readFile(path.join(input,'airports.json')))
    .find(airport=>airport.id===trace.airportLayout).layouts;
  const load=id=>sprites.get(id);
  function buildModel(recipe,texture){
    const once=(key,make)=>{key=`${row.climate}:${key}`;if(!built.has(key))built.set(key,make());return built.get(key);};
    if(recipe.industryLayout)return composeIndustry(recipe.industryLayout,(part,name,tile)=>once(`tile ${tile}`,()=>buildModel(part,name)),texture);
    if(recipe.cutTile){const {key,scene,x,z,...rule}=recipe.cutTile;return cutTile(once('scene '+key,()=>traceMapObject(scene,load,texture)),x,z,texture,rule);}
    if(recipe.compact)return assembleAirportLayout([[0,0,0]],()=>traceMapObject(recipe,load,texture),texture);
    if(recipe.particle!==undefined)return voxelParticle(load(recipe.particle),texture);
    if(recipe.shadow!==undefined)return groundShadow(load(recipe.shadow),texture);
    const project=recipe.material?textureMaterialObject:recipe.groundSlope!==undefined?slopedGroundObject:traceMapObject;
    return project(recipe,load,texture);
  }
  const frames=layouts?.map((layout,index)=>({layout,label:`Nativní sestava ${index+1}`}))??trace.frames??[{}];
  const framedModels=[];
  let previewBounds;
  if(frames[0].particle!==undefined||trace.fixedPreview){
    for(const [index,frame] of frames.entries()){
      climateNow=frame.sourceClimate??row.climate;
      const recipe={...trace,...frame},texture=`atlases/${row.id}-${index}.png`;
      for(const id of spriteIds(recipe))await loadSource(id);
      framedModels.push(buildModel(recipe,texture));
    }
    const bounds=framedModels.map(({model})=>modelBounds(model));
    previewBounds=[Math.min,Math.max].map((edge,end)=>bounds[0][end].map((_,axis)=>edge(...bounds.map(b=>b[end][axis]))));
  }
  for(const [index,frame] of frames.entries()){
    climateNow=frame.sourceClimate??row.climate;
    const recipe={...trace,...frame};
    const tiles=new Map(),ids=new Set();
    if(recipe.layout){
      for(const id of new Set(recipe.layout.map(([,,tile])=>tile))){
        const tile=JSON.parse(await readFile(path.join(airportTiles,`objects/airport-tile-${id}.json`)));
        assert.equal(tile.status,'authored-object',`Expected an authored airport tile ${id}`);
        // Keep exactly the current tile's first pose, including any approved corrections.
        const [variant]=tile.variants;
        for(const patch of variant.patches){
          const sprite=patch.source_sprite;
          await loadSource(sprite);
          assert.deepEqual(patch,sourcePatches.get(sprite),`Unexpected provenance in airport tile ${id}`);
          ids.add(sprite);
        }
        const model=JSON.parse(await readFile(path.join(airportTiles,variant.file)));
        const atlas=decodePNG(await readFile(path.join(airportTiles,variant.texture_file)));
        tiles.set(id,{model,atlas});
      }
    }else{
      for(const id of spriteIds(recipe))ids.add(id);
      for(const id of ids)await loadSource(id);
    }
    const file=`meshes/${row.id}-${index}.json`,texture_file=`atlases/${row.id}-${index}.png`;
    let result;
    if(recipe.layout)result=assembleAirportLayout(recipe.layout,id=>tiles.get(id),texture_file);
    else result=framedModels[index]??buildModel(recipe,texture_file);
    const {model,atlas}=result;
    if(previewBounds)model.preview_bounds=previewBounds;
    await writeFile(path.join(output,texture_file),encodePNG(atlas),{flag:'wx'});
    await writeFile(path.join(output,file),JSON.stringify(model)+'\n',{flag:'wx'});
    const method={geometry:recipe.description,registration:recipe.drawing?{
        sprite:recipe.drawing.sprite,anchor:[recipe.drawing.left,recipe.drawing.top],ground:recipe.materialGround,
      }:recipe.components?{
        components:recipe.components.map(({sprite,anchor,layers})=>layers?{layers,anchor}:{sprite,anchor}),
        ground_overlays:recipe.groundOverlays??[],
      }:recipe.industryLayout??recipe.layout??recipe.tiles??recipe.materialGround??recipe.anchor??'native-tile',
      textures:recipe.layout||recipe.industryLayout?'Samostatné UV původních dlaždic jsou přepočtené do společného atlasu.':
        recipe.particle!==undefined?'Každá prostorová částice používá barvu svého zdrojového pixelu.':
        recipe.shadow!==undefined?'Alfa původního spritu vymezuje ztmavenou plochu.':
        recipe.drawing?'Viditelné plochy jsou promítnuté ze zdrojového spritu podle hloubky. Skryté plochy přebírají protější kresbu nebo vzorek materiálu.':
        recipe.material?'Výřezy z původních spritů pro jednotlivé materiály.':recipe.sprite||recipe.tiles||recipe.components?.length?
        'Projekce viditelných ploch, odvrácené plochy používají odpovídající původní materiál.':
        'Odečet původního podkladového spritu do jedné dlaždice bez opakování značení.',
      checks:model.trace??null};
    variants.push({label:frame.label??'Ruční návrh',file,texture_file,patches:[...ids].map(id=>sourcePatches.get(id)),method});
  }
  return {...row,name:trace.name??row.name,status:'authored-object',description:trace.description,
    scope:'Individually traced map object using pinned OpenGFX sprite pixels.',method:variants[0].method,
    ...(trace.nativeSprites?{native_sprites:trace.nativeSprites}:{}),
    href:'/object-study.html?id='+encodeURIComponent(row.id),approved:false,
    variants};
}
