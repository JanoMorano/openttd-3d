// GPL-2.0-only. Carve a voxel model of a sprite instead of guessing its shape.
//
// The projection fixes a tile cell's screen column: a column of voxels at tile
// cell (u,v) always lands at screen.x = (v-u)*2, and raising it by one world unit
// moves it one pixel up. So for each cell there is exactly one unknown — how tall
// it is — and the sprite answers it: the tallest column whose own pixels all fall
// inside the drawing. That is a carve from the silhouette, not an invention, and
// unlike a per-pixel voxelisation it cannot collapse into a camera-facing
// billboard, which ADR-011 forbids.
//
// Columns of equal height are then merged into as few boxes as possible, so the
// result is still a recipe of boxes rather than two hundred separate cubes.
import {readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG} from './png-rgba.mjs';
import {buildRecipe,TILE_SIZE} from './voxel-primitives.mjs';
import {silhouetteOf} from './iso-render.mjs';
import {draftRecipes} from './draft-recipes.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));
const CELLS=16;                 // One cell per world unit: the tile's own voxel grid.
const INSIDE=0.97;              // Allow a pixel or two of the artist's own ragged edge.

const frameFor=(record,image)=>({left:Math.min(record.offset[0],-32)-4,top:Math.min(record.offset[1],0)-4,
  width:Math.max(record.offset[0]+image.width,32)-Math.min(record.offset[0],-32)+8,
  height:Math.max(record.offset[1]+image.height,32)-Math.min(record.offset[1],0)+8});

/** Opaque pixels of the sprite over its ground tile, in screen space. */
function targetMask(layers,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const {image,offset} of layers)
    for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
      if(image.rgba[(y*image.width+x)*4+3]===0)continue;
      const fx=offset[0]+x-frame.left,fy=offset[1]+y-frame.top;
      if(fx>=0&&fy>=0&&fx<frame.width&&fy<frame.height)mask[fy*frame.width+fx]=1;
    }
  return mask;
}

/** Tallest column at this cell whose whole projection stays inside the drawing. */
function carveColumn(u,v,cell,ceiling,target,frame){
  let best=0;
  for(let h=1;h<=ceiling;h++){
    const mask=silhouetteOf(buildRecipe([["box",u*cell,v*cell,0,cell,cell,h]]),frame);
    let n=0,inside=0;
    for(let i=0;i<mask.length;i++)if(mask[i]){n++;if(target[i])inside++;}
    if(!n)break;
    if(inside/n>=INSIDE)best=h;else break; // Once it pokes out, taller only pokes further.
  }
  return best;
}

/** Merge equal-height cells into maximal boxes, so the recipe stays readable. */
function mergeColumns(heights,cells,cell){
  const taken=new Uint8Array(cells*cells),parts=[];
  const at=(u,v)=>heights[u*cells+v];
  for(let u=0;u<cells;u++)for(let v=0;v<cells;v++){
    const h=at(u,v);
    if(!h||taken[u*cells+v])continue;
    let width=1;
    while(u+width<cells&&at(u+width,v)===h&&!taken[(u+width)*cells+v])width++;
    let depth=1;
    grow: while(v+depth<cells){
      for(let k=0;k<width;k++)if(at(u+k,v+depth)!==h||taken[(u+k)*cells+v+depth])break grow;
      depth++;
    }
    for(let a=0;a<width;a++)for(let b=0;b<depth;b++)taken[(u+a)*cells+v+b]=1;
    parts.push(["box",Number((u*cell).toFixed(2)),Number((v*cell).toFixed(2)),0,
      Number((width*cell).toFixed(2)),Number((depth*cell).toFixed(2)),Number(h.toFixed(2))]);
  }
  return parts;
}

export async function voxelise(exportDir,subject,limit){
  exportDir=path.resolve(exportDir);
  const {models}=await draftRecipes(exportDir,limit,subject);
  const records=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const byId=new Map(records.filter(s=>s.climate===0).map(s=>[s.id,s]));
  const cache=new Map();
  const load=async id=>{
    if(!cache.has(id)){const record=byId.get(id);
      cache.set(id,{record,image:decodePNG(await readFile(path.join(exportDir,record.file)))});}
    return cache.get(id);
  };
  const report=[];
  for(const [id,model] of Object.entries(models)){
    const state=model.states[0];
    const {record,image}=await load(state.source_sprite);
    const ground=await load(state.ground_sprite);
    const frame=frameFor(record,image);
    const target=targetMask([{image:ground.image,offset:ground.record.offset},{image,offset:record.offset}],frame);
    const cell=TILE_SIZE/CELLS;
    const ceiling=Math.max(2,Math.ceil(image.height-record.offset[1]*0+(-record.offset[1])+TILE_SIZE));
    // The bare carve maximises every column on its own, and a column nearer the
    // camera is drawn lower, so it may grow taller before it pokes out of the
    // drawing. The result is a staircase ramping towards the viewer — correct
    // from the sprite's angle and absurd from any other.
    //
    // Only the rearmost cells actually touch the silhouette's top edge; the ones
    // in front of them are hidden and the drawing says nothing about their height.
    // Carrying the rear bound forward therefore flattens the roof to what the
    // sprite really shows: for a plain block it gives exactly one flat height.
    const bound=new Array(CELLS*CELLS).fill(0);
    for(let u=0;u<CELLS;u++)for(let v=0;v<CELLS;v++)
      bound[u*CELLS+v]=carveColumn(u,v,cell,ceiling,target,frame);
    const heights=new Array(CELLS*CELLS).fill(0);
    for(let u=0;u<CELLS;u++)for(let v=0;v<CELLS;v++){
      let h=bound[u*CELLS+v];
      if(u)h=Math.min(h,heights[(u-1)*CELLS+v]);
      if(v)h=Math.min(h,heights[u*CELLS+v-1]);
      heights[u*CELLS+v]=h;
    }
    const parts=mergeColumns(heights,CELLS,cell);
    assert(parts.length,`Sprite ${state.source_sprite} carved to nothing`);
    for(const s of model.states)s.parts=parts;
    model.name=`${model.name.replace(/ · .*$/,'')} · voxely`;
    model.measured={...model.measured,voxelised:true,cells:CELLS,masses:parts.length,
      tallest:Math.max(...heights)};
    report.push({id,parts:parts.length,tallest:Math.max(...heights)});
  }
  return {models,report};
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length<5){console.error('Usage: node web/object-catalog/voxelise.mjs <native-export> <towns|industries|trees> <out.json> [limit]');process.exitCode=1;}
  else{
    const {models,report}=await voxelise(process.argv[2],process.argv[3],Number(process.argv[5]||0));
    const out={format:1,license:'GPL-2.0-only',
      reference:'OpenGFX 8.0 ogfx1_base.grf; carved from the sprite silhouette',
      authoring:'Height field carved from the drawing: one column per world unit, each as tall as the sprite allows, then merged into boxes. The sprite is projection-mapped onto the result; hidden faces sample across the tile diagonal.',
      review_status:'draft',models};
    await writeFile(path.resolve(process.argv[4]),JSON.stringify(out,null,2)
      .replace(/\[\s*\n\s*"(box)",\s*\n\s*((?:-?[\d.]+,\s*\n\s*)*-?[\d.]+)\s*\n\s*\]/g,
        (_,n,a)=>`["${n}", ${a.replace(/\s*\n\s*/g,' ')}]`)+'\n');
    const parts=report.reduce((n,r)=>n+r.parts,0);
    console.log(`PASS: ${report.length} spritů vyřezáno, ${parts} kvádrů celkem, průměr ${(parts/report.length).toFixed(1)} na model.`);
  }
}
