// GPL-2.0-only. First-draft recipes for every town sprite, from its own measurements.
//
// This writes starting points, not finished models. Three numbers come straight
// out of the projection and the sprite's own native offset, so they are measured
// rather than guessed:
//
//   footprint f = width / 4          the tile diamond is four times its own side
//   height    h = 16 - f - offsetY   the apex sits over the footprint's north corner
//   eaves                            the first row that reaches the full width
//
// Everything above the eaves becomes a hipped roof, everything below a block.
// A real building is more than that, so each draft is expected to be corrected by
// hand where the reprojection metric says it is worth it.
import {readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {decodePNG} from './png-rgba.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));

/** Opaque pixels per row, which is what the silhouette is made of. */
const profile=image=>Array.from({length:image.height},(_,y)=>{
  let n=0;for(let x=0;x<image.width;x++)if(image.rgba[(y*image.width+x)*4+3]===255)n++;return n;});

/** Native construction states, four rows per house, straight from the table. */
async function nativeStates(){
  const table=await readFile(path.join(root,'src/table/town_land.h'),'utf8');
  const constants=new Map([...(await readFile(path.join(root,'src/table/sprites.h'),'utf8'))
    .replace(/\/\/[^\n]*/g,'').matchAll(/\b([A-Z][A-Z0-9_]+)\s*=\s*(\d+)/g)].map(m=>[m[1],Number(m[2])]));
  const number=token=>constants.has(token)?constants.get(token):Number(token);
  const rows=table.split('_town_draw_tile_data[] = {')[1].split('\n')
    .filter(l=>l.trim().startsWith('M(')).map(l=>l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',').map(s=>s.trim()));
  assert.equal(rows.length%4,0,'Town draw table is four rows per house');
  return Array.from({length:rows.length/4},(_,house)=>rows.slice(house*4,house*4+4)
    .map((e,state)=>({state,ground:number(e[0]),source:number(e[2])})));
}

/**
 * Industry tiles carry their sprites in the same draw rows as towns:
 * `[origin_x, origin_y, extent_x, extent_y, extent_z, ?, ground, pal, building, pal]`.
 * The native extent is a sorting box, not the artwork's footprint — house 8 has a
 * 16x16 box around a building half that wide — so the shape still comes from the fit.
 */
async function industryTargets(){
  const tiles=JSON.parse(await readFile(path.join(root,'assets/world3d/v2/structures/industries.vox.json'),'utf8')).tiles;
  const number=v=>typeof v==='number'?v:parseInt(v,16);
  const targets=[];
  for(const tile of tiles){
    const last=tile.draws[tile.draws.length-1];if(!last)continue;
    const source=number(last[8]);if(!source)continue;
    targets.push({key:`industry-${tile.id}`,label:`${tile.family} · díl ${tile.id}`,
      states:[{state:0,name:'Díl průmyslu',source,ground:number(last[6])}]});
  }
  return targets;
}

/**
 * Trees: `_tree_layout_sprite` lists sixteen layout slots per type and each slot
 * runs through seven growth frames. The tree is fullest at frame three — its
 * opaque pixel count peaks there (692) and falls away after (483, 396, 239) as
 * the leaves go — so frame three is the grown tree, not the last one.
 */
async function treeTargets(){
  const source=await readFile(path.join(root,'src/table/tree_land.h'),'utf8');
  const rows=[...source.slice(source.indexOf('_tree_layout_sprite')).matchAll(/\{\s*(0x[\da-f]+)\s*,/gi)].map(m=>Number(m[1]));
  const targets=[];
  for(let type=0;type<41;type++){
    const base=rows[type*16];
    if(!base)continue;
    targets.push({key:`tree-${type}`,label:`Strom ${type}`,
      states:[{state:0,name:'Dospělý strom',source:base+3,ground:3924}]});
  }
  return targets;
}

/** Town houses: four construction states per house, the third one finished. */
async function townTargets(){
  const coverage=JSON.parse(await readFile(path.join(root,'assets/world3d/v2/structures/town-coverage.json'),'utf8'));
  const houses=await nativeStates();
  return houses.map((states,house)=>({key:`house-${house}`,
    label:(coverage.entries[house]?.source_name??`house ${house}`).replaceAll('_',' ').toLowerCase(),
    states:[2,3].map(state=>({state,
      name:state===2?'Hotová budova · holá zem':'Hotová budova · dokončený podklad',
      source:states[2].source,ground:states[state].ground}))}));
}

export async function draftRecipes(exportDir,limit,subject='towns'){
  exportDir=path.resolve(exportDir);
  const records=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const byId=new Map(records.filter(s=>s.climate===0).map(s=>[s.id,s]));
  const targets=subject==='industries'?await industryTargets():subject==='trees'?await treeTargets():await townTargets();
  const seen=new Set(),models={},skipped=[];
  for(const target of targets){
    const finished=target.states[0];
    if(!finished.source||seen.has(finished.source))continue;
    const record=byId.get(finished.source);
    if(!record){skipped.push({key:target.key,sprite:finished.source,why:'chybí v exportu'});continue;}
    seen.add(finished.source);
    if(limit&&Object.keys(models).length>=limit)break;
    const image=decodePNG(await readFile(path.join(exportDir,record.file)));
    const widths=profile(image),full=Math.max(...widths);
    if(!full){skipped.push({key:target.key,sprite:finished.source,why:'prázdný sprite'});continue;}
    // Invert the projection for a square footprint. screen.x = (wy-wx)*2 fixes the
    // size and the east-west placement; the sprite's lowest row is the footprint's
    // south corner at ground level, which fixes the rest.
    //   f = W/4,  (y0-x1) = offsetX/2,  (x1+y1) = offsetY + H,  h = H - 2f
    const f=Math.min(16,Math.max(1.5,record.width/4));
    const south=record.offset[1]+image.height;        // x0+y0+2f
    const east=record.offset[0]/2;                    // y0-x0-f
    const height=image.height-2*f;
    const place=v=>Number(Math.max(-1,Math.min(17-f,v)).toFixed(2));
    const x0=place((south-2*f-east-f)/2),y0=place((south-2*f+east+f)/2);
    const size=Number(f.toFixed(2));
    let parts,template;
    if(height<1){
      // Nothing stands up here: a kerb, a fence line or a piece of paving.
      template='slab';
      parts=[["box",x0,y0,0,size,size,1]];
    }else if(height<6){
      // Too low for a roof to read; one low mass covers the silhouette honestly.
      template='low';
      parts=[["box",x0,y0,0,size,size,Number(height.toFixed(2))]];
    }else{
      template='block-and-roof';
      // The eaves are where the silhouette first reaches its full width.
      const eavesRow=widths.findIndex(w=>w>=full*0.98);
      const eaves=Math.max(1,Math.min(height-1,height-(eavesRow)));
      const inset=f/2>2.5?2:Math.max(0.5,f/4);
      parts=[["box",x0,y0,0,size,size,Number(eaves.toFixed(2))]];
      if(height-eaves>0.5)parts.push(["hip",Number((x0-0.6).toFixed(2)),Number((y0-0.6).toFixed(2)),
        Number(eaves.toFixed(2)),Number((f+1.2).toFixed(2)),Number((f+1.2).toFixed(2)),
        Number((height-eaves).toFixed(2)),inset]);
    }
    models[target.key]={name:`${target.label} · ${template}`,
      measured:{sprite:finished.source,width:record.width,height:image.height,offset:record.offset,
        footprint:size,origin:[x0,y0],world_height:Number(height.toFixed(2)),template},
      states:target.states.map(({state,name,ground})=>({state,name,
        source_sprite:finished.source,ground_sprite:ground,parts}))};
  }
  return {models,skipped};
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length<4){console.error('Usage: node web/object-catalog/draft-recipes.mjs <native-export> <out.json> [limit] [towns|industries|trees]');process.exitCode=1;}
  else{
    const {models,skipped}=await draftRecipes(process.argv[2],Number(process.argv[4]||0),process.argv[5]||'towns');
    const out={format:1,license:'GPL-2.0-only',
      reference:'OpenGFX 8.0 ogfx1_base.grf; one draft per unique finished town sprite',
      authoring:'Automatic first drafts: footprint, height and eaves measured from the sprite and its native offset, shaped as a block under a hipped roof. Not authored, not reviewed.',
      review_status:'draft',models};
    await writeFile(path.resolve(process.argv[3]),JSON.stringify(out,null,2)
      .replace(/\[\s*\n\s*"(box|hip|gable|prism|wedge|round|cone|dome)",\s*\n\s*((?:-?[\d.]+,\s*\n\s*)*-?[\d.]+)\s*\n\s*\]/g,
        (_,name,args)=>`["${name}", ${args.replace(/\s*\n\s*/g,' ')}]`)+'\n');
    console.log(`PASS: ${Object.keys(models).length} návrhů, ${skipped.length} přeskočeno.`);
    for(const s of skipped.slice(0,5))console.log('  přeskočeno',s.key,'sprite',s.sprite,'—',s.why);
  }
}
