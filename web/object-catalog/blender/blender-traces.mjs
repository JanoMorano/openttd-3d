// GPL-2.0-only. Catalog objects whose shape is modelled in Blender.
// The OBJ is the export of build_headframe.py with the parameters in the
// matching .json, in tile coordinates; textures still come from the native
// sprites by projection. The anchor is OpenTTD's bounding-box origin of the
// building sprite (industry_land.h), so the model sits where the game draws it.
import {readFileSync} from 'node:fs';
import path from 'node:path';
import {decodePNG} from '../png-rgba.mjs';
import {objToParts,shiftParts,anchorFromOrigin} from './obj-format.mjs';
import {rearSwatches,hiddenFill} from './shape.mjs';
import {sceneTiles,sceneRecipe} from './scene.mjs';
import {POWER_STATION_TRACES} from '../industry-power-station.mjs';

const model=name=>objToParts(readFileSync(new URL(`./models/${name}.obj`,import.meta.url),'utf8'));
// Coal mine tile 1: sprites 0x7dd-0x7df with origin dx 7, dy 0.
const headframeAnchor=anchorFromOrigin(7,0);
const headframe=shiftParts(model('industry-tile-1-a8'),headframeAnchor);

// Power station tile 10: transformer 0x806 with origin dx 1, dy 2. Part
// names carry the tile prefix like the recipe ("10-conductor").
const substationAnchor=anchorFromOrigin(1,2),[sax,saz]=substationAnchor;
const substation=shiftParts(model('industry-tile-10-x13'),substationAnchor).map(p=>({...p,name:'10-'+p.name}));
// Faces turned away from the camera get one ceramic pixel of sprite 2054
// instead of the steel that the gantry paints over the insulators; spark
// cubes take their own pixel of the spark sprite.
const facing=q=>q.normal[0]+2*q.normal[1]+q.normal[2]>0;
const substationSwatch=spark=>q=>{
  if(q.part.startsWith('10-spark-')){const [,,x,y]=q.part.split('-');return [spark,Number(x),Number(y)];}
  return (q.part==='10-ceramic'||q.part==='10-cap')&&!facing(q)?[2054,1,26]:undefined;
};
// Sparks 2055-2060 as in industry-power-station.mjs, but placed from the
// building's position in the game (−21, −24) instead of the old (−23, −22).
const sparkOrigins=[[11,23],[11,11],[14,6],[13,3],[18,1],[15,0]];
function sparkCubes(load,spark){
  const sprite=load(spark),[dx,dy]=sparkOrigins[spark-2055],[left,top]=sprite.meta.offset,cubes=[];
  for(let sy=0;sy<sprite.height;sy++)for(let sx=0;sx<sprite.width;sx++){
    if(sprite.rgba[(sy*sprite.width+sx)*4+3]!==255)continue;
    const u=(-21+dx+left+sx+.5)/4,screenY=-24+dy+top+sy+.5,a=8+u,v=8-u,y=a+v-screenY;
    cubes.push({kind:'box',name:`10-spark-${sx}-${sy}`,x0:a-.155-sax,y0:y-.34,z0:v-.155-saz,x1:a+.155-sax,y1:y+.34,z1:v+.155-saz});
  }
  return cubes;
}
// traceMapObject calls parts() without a sprite loader; read the spark
// sprites from the active OpenGFX extract then.
let records;
function catalogSprite(id){
  const root=new URL('../../../',import.meta.url).pathname;
  const active=JSON.parse(readFileSync(path.join(root,'models/v2/OBJECT-CATALOG-20261101/active-proposals.json')));
  records??=new Map(JSON.parse(readFileSync(path.join(active.input,'sprites.json'))).filter(s=>s.climate===0).map(s=>[s.id,s]));
  const meta=records.get(id);
  return {...decodePNG(readFileSync(path.join(active.input,meta.file))),meta,id};
}
const power10=POWER_STATION_TRACES['industry-tile-10'];
const substationFrame=(spark,label)=>({sprite:2054,ground:3924,sources:[3924,2054,...(spark?[spark]:[])],anchor:substationAnchor,uvDensity:6,samplePixelCells:true,
  holes:'ground',preciseGround:true,read:()=>({}),faceSwatch:substationSwatch(spark),label,
  ...(spark?{paletteSprites:[spark]}:{}),
  parts:load=>spark?[...substation,...sparkCubes(typeof load==='function'?load:catalogSprite,spark)]:substation});

export const BLENDER_TRACES={
  'industry-tile-1':{category:1,name:'Uhelný důl · díl 1',fixedPreview:true,blender:true,
    description:'Těžní věž postavená v Blenderu od nuly (build_headframe.py, varianta a8) a posazená podle kotvy OpenTTD (původ 7, 0): budova na ocelových nohách s výztuhami, valbová střecha, příhradová věž, kruhová kola s paprsky, osa a dvě lana. Barvy jsou promítnuté ze spritů 2013–2015 na zemi 2022.',
    frames:[2013,2014,2015].map((sprite,i)=>({sprite,ground:2022,sources:[2022,sprite],anchor:headframeAnchor,uvDensity:6,samplePixelCells:true,
      holes:'ground',preciseGround:true,read:()=>({}),parts:()=>headframe,label:`Kolo · snímek ${i+1}`}))},
  'industry-tile-10':{...power10,blender:true,
    description:'Transformátor postavený v Blenderu (build_substation.py, varianta x13) na kotvě OpenTTD (původ 1, 2): dvě řady izolátorů s talíři a koulemi, příhradový rám s výztuhami, smyčka vodiče a dvě nádoby s kopulí. Barvy jsou promítnuté ze spritu 2054 na zemi 3924; odvrácené strany izolátorů mají barvu keramiky. Jiskry 2055–2060 jsou malé kostky s vlastními pixely, stavební stav zůstává z původního receptu.',
    frames:[substationFrame(0,power10.frames[0].label),power10.frames[1],
      ...power10.frames.slice(2).map((f,i)=>substationFrame(2055+i,f.label))]},
};

// Tiles listed in models/tiles.json (written by install-tiles.mjs) take the
// Blender shape in the finished frame and in every stage the game draws with
// the same sprite alone; `poses` lists sprites that share one shape (a turning
// wheel). Other stages stay with the recipe.
const groundOf=(frame,i,ground,sprite)=>{const g=i&&frame.sources?.length===2?frame.sources[0]:ground;return {ground:g,sources:[g,sprite]};};
export function applyBlenderTiles(traces){
  for(const {tile,also=[],poses,empty,sprite,ground,origin,description} of JSON.parse(readFileSync(new URL('./models/tiles.json',import.meta.url),'utf8'))){
    const name=`industry-tile-${tile}`;
    if(empty){ // the game draws a transparent pixel here: bare ground
      const base=traces[name];
      traces[name]={...base,blender:true,description,frames:base.frames.map((f,i)=>i?f:{ground,sources:[ground],label:f.label})};
      continue;
    }
    const anchor=anchorFromOrigin(...origin),shape=JSON.parse(readFileSync(new URL(`./models/${name}.json`,import.meta.url),'utf8'));
    const surfaceSwatches=rearSwatches(shape),surfaceFill=hiddenFill(shape),parts=shiftParts(model(name),anchor);
    for(const id of [tile,...also]){
      const key=`industry-tile-${id}`,base=traces[key];
      traces[key]={...base,blender:true,
        description:`${description} Tvar z Blenderu, barvy promítnuté ze spritu ${poses?`${poses[0]}–${poses.at(-1)}`:sprite} na zemi ${ground}; ostatní stavy zůstávají z původního receptu.`,
        frames:base.frames.map((f,i)=>{
          const last=f.sources?.at(-1),own=poses?.includes(last)?last:sprite;
          if(i&&!(f.sources?.length===2&&last===own))return f;
          return {sprite:own,...groundOf(f,i,ground,own),anchor,uvDensity:6,samplePixelCells:true,
            holes:'ground',preciseGround:true,read:()=>({}),parts:()=>parts,surfaceSwatches,surfaceFill,label:f.label};
        })};
    }
  }
  // Coal mine tile 0 is tile 1 with the wheel standing still (sprite 2013).
  const still=traces['industry-tile-1'].frames[0],tile0=traces['industry-tile-0'];
  traces['industry-tile-0']={...tile0,blender:true,
    description:'Těžní věž se stojícím kolem: stejný tvar z Blenderu jako díl 1 (build_headframe.py, a8), barvy promítnuté ze spritu 2013 na zemi 2022; stavební stavy zůstávají z původního receptu.',
    frames:tile0.frames.map((f,i)=>i&&f.sources?.at(-1)!==2013?f:{...still,...groundOf(f,i,2022,2013),label:f.label})};
  return traces;
}

// Scenes listed in models/scenes.json (written by install-scenes.mjs) follow
// several sprites at once: whole mines and the oil rig with every stage, and
// single tiles whose picture is split between ground, building and children.
export function applyScenes(traces){
  for(const {id,name,names={},also=[],stages,cut,together=true,owners={},poses={},labels,description} of JSON.parse(readFileSync(new URL('./models/scenes.json',import.meta.url),'utf8'))){
    const shape=JSON.parse(readFileSync(new URL(`./models/scene-${id}.json`,import.meta.url),'utf8')),tiles=sceneTiles(id);
    const meshes=new Map(model(`scene-${id}`).map(p=>[p.name,p.faces]));
    const frame=(at,swap)=>{const [stage,step]=[at].flat();return {...sceneRecipe(shape,tiles,stage,{meshes,swap,step}),...(step===undefined?{}:{nativeStep:step}),compact:true};};
    // The old recipe's own way of drawing must not leak into the new frames.
    const bare=({material,materialGround,terrainHeight,terrainMask,...rest})=>rest;
    const text=`${description} Tvar z Blenderu, barvy promítnuté ze všech původních spritů najednou.`,old=traces[id]??{category:2,name,frames:[{label:'Hotovo'}]}; // a depot or station has no older recipe
    // null keeps the old frame at that place
    const frames=stages.map((stage,i)=>stage===null?old.frames[i]:({label:labels?.[i]??old.frames[i].label,...frame(stage)}));
    traces[id]={...bare(old),blender:true,fixedPreview:true,description:text,frames:[...frames,...old.frames.slice(stages.length)]};
    const all=f=>[...new Set(f.flatMap(({sources})=>sources))];
    traces[id].extraSprites=[...new Set([...(old.extraSprites??[]),...all(frames.filter(f=>f.sources))])];
    for(const same of also)traces[same]={...traces[id],name:names[same]??name}; // rows that draw the same thing
    if(!cut)continue;
    const seen=new Set(),own=Object.entries(owners).map(([name,tile])=>{const [x,z]=tiles.find(t=>t[2]===tile);return [name,[x/16,z/16]];});
    const cutOut=(key,x,z,scenes,labels)=>{
      const before=traces[key];
      traces[key]={...bare(before),blender:true,fixedPreview:true,description:text+' Díl je vyříznutý z celku.',
        extraSprites:[...new Set([...(before.extraSprites??[]),...all(scenes)])],
        frames:[...scenes.map((scene,i)=>({label:labels[i],sources:scene.sources,...(scene.nativeStep===undefined?{}:{nativeStep:scene.nativeStep}),cutTile:{key:`${id}:${scene.pose??i}`,scene,x:x/16,z:z/16,together,own}})),...before.frames.slice(scenes.length)]};
    };
    for(const [x,z,tile] of tiles){
      const key=`industry-tile-${tile}`;
      if(seen.has(tile)||tile===24)continue; // 24 is open sea
      seen.add(tile);
      // Of moving equipment a still tile keeps only the frames it had.
      const mine=stages.some(Array.isArray)?frames.slice(0,traces[key].frames.length):frames;
      cutOut(key,x,z,mine,mine.map((f,i)=>labels?.[i]??traces[key].frames[i]?.label??f.label));
    }
    for(const [key,{tile,sprite,swap}] of Object.entries(poses)){
      const [x,z]=tiles.find(t=>t[2]===tile);
      cutOut(key,x,z,swap.map((n,i)=>({...frame(3,{[sprite]:n}),pose:i?'pose'+i:0})),traces[key].frames.map(f=>f.label));
    }
  }
  return traces;
}

// Construction stages listed in models/stages.json (install-tiles.mjs, jobs with
// `stage`): the same building earlier in time, on the game's own ground. They
// replace the hand-made frames that drew the same sprite.
export function applyBlenderStages(traces){
  const list=JSON.parse(readFileSync(new URL('./models/stages.json',import.meta.url),'utf8')),old={...traces};
  // An old frame may name the drawings of earlier stages too; the last one counts.
  const shown=(id,f)=>Math.max(...list.filter(e=>e.tile===id||e.also.includes(id)).map(e=>e.sprite).filter(n=>f.sources?.includes(n)));
  for(const {tile,also,sprite,ground,origin,at,label} of list){
    const name=`industry-tile-${tile}-s${sprite}`,anchor=anchorFromOrigin(...origin);
    const shape=JSON.parse(readFileSync(new URL(`./models/${name}.json`,import.meta.url),'utf8'));
    const surfaceSwatches=rearSwatches(shape),surfaceFill=hiddenFill(shape),parts=shiftParts(model(name),anchor);
    for(const id of [tile,...also]){
      const key=`industry-tile-${id}`,base=traces[key];
      traces[key]={...base,description:base.description?.replace(/(ostatní stavy zůstávají|stavební stavy? zůstáv\S+) z původního receptu/,'rozestavěné podoby jsou modelované zvlášť podle svých spritů'),extraSprites:[...new Set([...(base.extraSprites??[]),ground,sprite])],
        frames:base.frames.map((f,i)=>!i||f.blender||f.cutTile||(at?i!==at:shown(id,old[key].frames[i])!==sprite)?f:
          {sprite,ground,sources:[ground,sprite],anchor,uvDensity:6,samplePixelCells:true,holes:'ground',preciseGround:true,
            read:()=>({}),parts:()=>parts,surfaceSwatches,surfaceFill,label:label??f.label,stage:true})};
    }
  }
  return traces;
}
