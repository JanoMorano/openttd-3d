// GPL-2.0-only. Authored recipe + original sprite -> catalog mesh with real pixels.
//
// Geometry comes from the recipe, never from the artwork. The sprite is then
// projection-mapped onto that geometry through OpenTTD's own transform, which is
// what makes the hand-traced facade quads of the house-0 study unnecessary:
//   screen.x = (wy - wx) * 2        screen.y = (wy + wx) - wz
//   sprite pixel = screen - sprite offset
// Meshes are emitted in the catalog convention (x/z span one tile, y up), so one
// model y unit is one tile and the reprojection metric needs no fitted scale.
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {buildRecipe,TILE_SIZE} from './voxel-primitives.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url)),sha=b=>createHash('sha256').update(b).digest('hex');
// Nearest-neighbour enlargement. Eight keeps a single study crisp, but a whole
// batch of sprites would blow past the decoder's pixel ceiling, so step down
// until the packed atlas fits. The enlargement adds no image detail either way.
const SCALES=[8,4,2,1],PIXEL_BUDGET=12*1024*1024;
function pickScale(images){
  for(const scale of SCALES){
    const width=(Math.max(...images.map(i=>i.width))+2)*scale;
    const height=images.reduce((n,i)=>n+i.height+2,0)*scale;
    if(width*height<=PIXEL_BUDGET)return scale;
  }
  return 1;
}

/** Pack the sprites one above another with a one-source-pixel gutter, enlarged. */
function buildAtlas(images,SCALE){
  const width=(Math.max(...images.map(i=>i.width))+2)*SCALE;
  const height=images.reduce((n,i)=>n+i.height+2,0)*SCALE;
  const rgba=Buffer.alloc(width*height*4),slots=new Map();let top=0;
  for(const image of images){
    slots.set(image.id,{x:SCALE,y:top+SCALE,w:image.width,h:image.height});
    for(let y=-1;y<=image.height;y++)for(let x=-1;x<=image.width;x++){
      const i=(Math.max(0,Math.min(image.height-1,y))*image.width+Math.max(0,Math.min(image.width-1,x)))*4;
      for(let dy=0;dy<SCALE;dy++)for(let dx=0;dx<SCALE;dx++)
        image.rgba.copy(rgba,((top+(y+1)*SCALE+dy)*width+(x+1)*SCALE+dx)*4,i,i+4);
    }
    top+=(image.height+2)*SCALE;
  }
  return {width,height,rgba,slots};
}

/**
 * Turn a world-unit mesh into a catalog part, sampling the sprite by projection.
 * @param sprite Decoded source with its native offset and atlas slot.
 */
function project(mesh,sprite,atlas){
  const SCALE=atlas.scale;
  const slot=atlas.slots.get(sprite.id);assert(slot,`Sprite ${sprite.id} has no atlas slot`);
  const positions=[],uv0=[],sample=mesh.sample??mesh.positions;
  for(const [i,[wx,wy,wz]] of mesh.positions.entries()){
    positions.push([wy/TILE_SIZE,wz/TILE_SIZE,wx/TILE_SIZE]);
    // Geometry stands where the recipe put it; the pixel is read where the
    // sprite actually drew that surface, which for a hidden face is its opposite.
    const [sx,sy,sz]=sample[i];
    const px=Math.max(0,Math.min(slot.w,(sy-sx)*2-sprite.offset[0]));
    const py=Math.max(0,Math.min(slot.h,(sy+sx)-sz-sprite.offset[1]));
    uv0.push([(slot.x+px*SCALE)/atlas.width,(slot.y+py*SCALE)/atlas.height]);
  }
  // Positions move from world order to catalog order, so the normals must move
  // with them: world (x,y,z) becomes catalog (y,z,x). Leaving them behind gave
  // every face the normal of a different axis.
  const normals=mesh.normals.map(([nx,ny,nz])=>[ny,nz,nx]);
  // Texture owns appearance; a white tint proves the pixels come from the atlas.
  // `rows` and `hidden` are diagnostics: they let the measuring tools group
  // faces by the recipe row that made them, not by a normal several rows share.
  return {positions,normals,uv0,colours:positions.map(()=>[1,1,1,1]),indices:mesh.indices,
    ...(mesh.rows?{rows:mesh.rows,hidden:mesh.hidden.map(Number)}:{})};
}

/** The tile the object stands on, taken from its own ground sprite. */
const groundMesh=()=>({
  positions:[[0,0,0],[TILE_SIZE,0,0],[TILE_SIZE,TILE_SIZE,0],[0,TILE_SIZE,0]],
  normals:Array.from({length:4},()=>[0,1,0]),indices:[0,1,2,0,2,3]});

export async function compileRecipes(recipeFile,exportDir,output){
  recipeFile=path.resolve(recipeFile);exportDir=path.resolve(exportDir);output=path.resolve(output);
  assert(['build','models'].some(d=>output.startsWith(path.join(root,d)+path.sep)),'Output must be a new directory under project build/');
  const recipes=JSON.parse(await readFile(recipeFile,'utf8'));
  assert.equal(recipes.format,1,'Unknown recipe format');
  const records=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const wanted=new Set();
  for(const model of Object.values(recipes.models))for(const state of model.states){wanted.add(state.source_sprite);wanted.add(state.ground_sprite);}
  const images=[],sources=[];
  for(const id of [...wanted].sort((a,b)=>a-b)){
    const record=records.find(s=>s.climate===0&&s.id===id);assert.ok(record,`Sprite ${id} missing from export`);
    const bytes=await readFile(path.join(exportDir,record.file));
    const image=decodePNG(bytes);assert.equal(image.width,record.width);assert.equal(image.height,record.height);
    images.push({...image,id,offset:record.offset});
    sources.push({source_sprite:id,source_file:record.file,sha256:sha(bytes),offset:record.offset,
      source_rect:[0,0,image.width,image.height],origin:record.origin,license:'GPL-2.0-only'});
  }
  const SCALE=pickScale(images);
  const atlas={...buildAtlas(images,SCALE),scale:SCALE},byId=new Map(images.map(i=>[i.id,i]));
  await mkdir(output,{recursive:false}); // Fails if a previous run is already there.
  await writeFile(path.join(output,'atlas.png'),encodePNG(atlas),{flag:'wx'});
  const manifest={schema:1,scale:SCALE,format:recipes.format,license:'GPL-2.0-only',reference:recipes.reference,
    authoring:recipes.authoring,recipe:path.relative(root,recipeFile),filter:'nearest',
    units:'Recipes are in OpenTTD world units; emitted meshes divide by TILE_SIZE so one y unit is one tile.',
    atlas:{file:'atlas.png',width:atlas.width,height:atlas.height},sources,models:[],native:[]};
  for(const [id,model] of Object.entries(recipes.models)){
    for(const state of model.states){
      const mesh=buildRecipe(state.parts);
      const parts=[project(mesh,byId.get(state.source_sprite),atlas),project(groundMesh(),byId.get(state.ground_sprite),atlas)];
      const peak=Math.max(...mesh.positions.map(p=>p[2]));
      const claimed=-byId.get(state.source_sprite).offset[1];
      const file=`${id}-state-${state.state}.json`;
      await writeFile(path.join(output,file),JSON.stringify({parts,
        preview_bounds:[[0,0,0],[1,peak/TILE_SIZE,1]],stage:state.state,name:state.name,
        recipe_rows:state.parts.length,texture_file:'atlas.png',unlit:false,authored:true})+'\n',{flag:'wx'});
      manifest.native.push({state:state.state,name:state.name,file,source_sprite:state.source_sprite,
        ground_sprite:state.ground_sprite,recipe_rows:state.parts.length,
        world_height:peak,sprite_height:claimed,height_delta:Number((peak-claimed).toFixed(2))});
    }
    manifest.models.push({id,name:model.name,states:model.states.length});
  }
  await writeFile(path.join(output,'manifest.json'),JSON.stringify(manifest,null,2)+'\n',{flag:'wx'});
  return manifest;
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length!==5){console.error('Usage: node web/object-catalog/compile-recipe.mjs <recipes.json> <native-export> <new-build-output>');process.exitCode=1;}
  else{
    const manifest=await compileRecipes(process.argv[2],process.argv[3],process.argv[4]);
    const rows=manifest.native.reduce((n,s)=>n+s.recipe_rows,0);
    for(const s of manifest.native)console.log(`${s.file}: ${s.recipe_rows} rows, height ${s.world_height} vs sprite ${s.sprite_height} (${s.height_delta>=0?'+':''}${s.height_delta})`);
    console.log(`PASS: ${manifest.models.length} models, ${manifest.native.length} states, ${rows} recipe rows, ${manifest.sources.length} pinned sprites.`);
  }
}
