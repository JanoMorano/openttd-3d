// GPL-2.0-only. How good could a tile-aligned voxel model of this sprite ever be?
//
// Every shape in the vocabulary is built from axis-aligned boxes standing on one
// tile, so the best any of them can do is bounded by the best height field: one
// column per world unit, each column as tall as suits the silhouette. This
// computes that bound per sprite, which turns "is 0.95 reachable?" from an
// opinion into a number.
//
// The columns are evaluated incrementally — each one's pixels are rasterised once
// per candidate height and then only added to or removed from a coverage count —
// so a 16x16 grid over the whole catalogue stays affordable.
import {readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';
import {draftRecipes} from './draft-recipes.mjs';
import {TILE_SIZE,buildRecipe} from './voxel-primitives.mjs';
import {silhouetteOf} from './iso-render.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));
const CELLS=16, PASSES=3;

/**
 * Screen pixels of one axis-aligned box, through the same triangle rasteriser the
 * search uses. Rasterising each column once per candidate height and then only
 * adding or removing its pixels is what keeps a 16x16 sweep affordable.
 */
function boxPixels(x,y,z,sx,sy,sz,frame){
  const mask=silhouetteOf(buildRecipe([["box",x,y,z,sx,sy,sz]]),frame);
  const pixels=[];
  for(let i=0;i<mask.length;i++)if(mask[i])pixels.push(i);
  return pixels;
}

const frameFor=(record,image)=>({left:Math.min(record.offset[0],-32)-4,top:Math.min(record.offset[1],0)-4,
  width:Math.max(record.offset[0]+image.width,32)-Math.min(record.offset[0],-32)+8,
  height:Math.max(record.offset[1]+image.height,32)-Math.min(record.offset[1],0)+8});

function maskOf(layers,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const {image,offset} of layers)
    for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
      if(image.rgba[(y*image.width+x)*4+3]===0)continue;
      const fx=offset[0]+x-frame.left,fy=offset[1]+y-frame.top;
      if(fx>=0&&fy>=0&&fx<frame.width&&fy<frame.height)mask[fy*frame.width+fx]=1;
    }
  return mask;
}

export async function ceilings(exportDir,subject,limit){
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
  const rows=[];
  for(const [id,model] of Object.entries(models)){
    const state=model.states[0];
    const {record,image}=await load(state.source_sprite);
    const ground=await load(state.ground_sprite);
    const frame=frameFor(record,image);
    const target=maskOf([{image:ground.image,offset:ground.record.offset},{image,offset:record.offset}],frame);
    let targetCount=0;for(const v of target)if(v)targetCount++;

    const cell=TILE_SIZE/CELLS;
    const top=Math.max(4,Math.ceil(model.measured.world_height*1.3));
    const ladder=[0];
    for(let h=1;h<=top;h=h<2?h+1:Math.ceil(h*1.35))ladder.push(h);
    if(ladder[ladder.length-1]!==top)ladder.push(top);

    // Ground tile is always there, in the model as in the sprite.
    const cover=new Int32Array(frame.width*frame.height);
    let both=0,covered=0;
    const add=(pixels,sign)=>{
      for(const p of pixels){
        const before=cover[p];cover[p]+=sign;const after=cover[p];
        if(before===0&&after>0){covered++;if(target[p])both++;}
        else if(before>0&&after===0){covered--;if(target[p])both--;}
      }
    };
    add(boxPixels(0,0,-1,TILE_SIZE,TILE_SIZE,1,frame),1);
    const score=()=>both/(targetCount+covered-both);

    const columns=[];
    for(let i=0;i<CELLS;i++)for(let j=0;j<CELLS;j++)
      columns.push({pixels:ladder.map(h=>h?boxPixels(i*cell,j*cell,0,cell,cell,h,frame):[]),height:0});
    // Greedy from an empty field is myopic: the first columns get heights that
    // suit a nearly empty model and three passes do not undo it. Start carved
    // instead — each column as tall as it can be while staying inside the
    // silhouette — which is already a good model, then let the passes trim it.
    for(const column of columns){
      let best=0;
      for(let k=1;k<ladder.length;k++){
        const pixels=column.pixels[k];
        if(!pixels.length)continue;
        let inside=0;for(const p of pixels)if(target[p])inside++;
        if(inside/pixels.length>=0.95)best=k;
      }
      column.height=best;add(column.pixels[best],1);
    }
    for(let pass=0;pass<PASSES;pass++)for(const column of columns){
      let bestIndex=column.height,bestValue=-1;
      add(column.pixels[column.height],-1);
      for(let k=0;k<ladder.length;k++){
        add(column.pixels[k],1);
        const value=score();
        add(column.pixels[k],-1);
        if(value>bestValue){bestValue=value;bestIndex=k;}
      }
      column.height=bestIndex;add(column.pixels[bestIndex],1);
    }
    rows.push({id,sprite:state.source_sprite,ceiling:Number(score().toFixed(4)),
      columns:columns.filter(c=>c.height).length});
  }
  return rows;
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length<4){console.error('Usage: node web/object-catalog/ceiling.mjs <native-export> <towns|industries|trees> [out.json] [limit]');process.exitCode=1;}
  else{
    const rows=await ceilings(process.argv[2],process.argv[3],Number(process.argv[5]||0));
    const v=rows.map(r=>r.ceiling).sort((a,b)=>a-b);
    const mean=v.reduce((n,x)=>n+x,0)/v.length;
    console.log(`${process.argv[3]}: ${rows.length} spritů, strop průměr ${mean.toFixed(3)}, medián ${v[Math.floor(v.length/2)].toFixed(3)}, min ${v[0].toFixed(3)}, max ${v[v.length-1].toFixed(3)}`);
    for(const t of [0.98,0.95,0.9])console.log(`   strop >= ${t}: ${v.filter(x=>x>=t).length} z ${v.length}`);
    if(process.argv[4])await writeFile(path.resolve(process.argv[4]),JSON.stringify(rows,null,2)+'\n');
  }
}
