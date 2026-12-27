// GPL-2.0-only. Finished industries composed from their own catalog tiles.
// Layouts come from the game (src/table/build_industry.h), the tiles from
// map-object-traces.mjs, so a whole industry always shows the same buildings
// as its separate tiles. Earlier construction stages stay with the recipes.
import {MAP_OBJECT_TRACES} from './map-object-traces.mjs';
import {assembleAirportLayout} from './airport-layout-export.mjs';
import {nativeLayouts} from './native-layouts.mjs';
import {stages as nativeStages} from './blender/tile.mjs';
export {nativeLayouts};

// Industries whose tiles are all ready to stand together.
export const COMPOSED=[0,1,2,3,4,6,7,8,9,10,12,13,14,16,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35];
// The eight fountain tiles are one fountain in eight phases of its jet:
// frame 0 is phase 1, frame 1 the dry base, frames 2-8 the later phases.
// The toffee quarry shows its drill in four positions.
// A layout names a tile by its number, or "tile:frame" for a later frame.
const POSES={
  32:(tile,frame)=>`${148+(tile-148+Math.max(0,frame-1))%8}${frame===1?':1':''}`,
  35:(tile,frame)=>tile===165&&frame?`165:${frame}`:tile,
  // The candy factory is wrapped as a present and then unwrapped; its rear tile is bare.
  27:(tile,frame)=>frame&&tile!==131?`${tile}:${frame}`:tile,
  // Frames 3-7 of the toy factory are the press cycle, as in tile 143.
  31:(tile,frame)=>frame<3?undefined:tile===143?`143:${frame}`:tile,
};

/** The frame of a tile that shows native stage 0-2, or null when the catalogue has none. */
function stageFrame(tile,stage){
  const {sprite,ground}=nativeStages(tile)[stage],frames=MAP_OBJECT_TRACES[`industry-tile-${tile}`].frames;
  if(!frames)return sprite===nativeStages(tile)[3].sprite?tile:null;
  const shows=f=>sprite?f.sources?.includes(sprite):f.sources?.at(-1)===ground;
  const at=[f=>shows(f)&&f.sources.includes(ground),shows].map(test=>frames.findIndex(test)).find(i=>i>=0);
  if(at===undefined)return null;
  return at?`${tile}:${at}`:tile;
}
/** Tiles of an unfinished industry frame, found by the native stage whose sprites the old frame drew. */
function stageLayout(layout,frame){
  for(const stage of [0,1,2]){
    const drawn=[...new Set(layout.map(([,,tile])=>nativeStages(tile)[stage].sprite).filter(Boolean))];
    if(!drawn.length||!drawn.every(n=>frame.sources.includes(n)))continue;
    const tiles=layout.map(([x,y,tile])=>[x,y,stageFrame(tile,stage)]);
    return tiles.every(t=>t[2]!==null)?tiles:null;
  }
  return null;
}

/** Finished frames of an industry recipe replaced by its composed tiles. */
export function composedIndustry(id,trace=MAP_OBJECT_TRACES[id],composed=COMPOSED){
  const number=+id.match(/^industry-(\d+)$/)?.[1];
  if(!composed.includes(number))return trace;
  const layouts=nativeLayouts(number),stages=trace.frames.length/layouts.length;
  if(!Number.isInteger(stages))throw Error('Unexpected frames of '+id);
  const frames=trace.frames.map((frame,i)=>{
    const step=i%stages,plan=layouts[Math.floor(i/stages)];
    let layout=plan.map(([x,y,tile])=>[x,y,POSES[number]?.(tile,step)??(step?null:tile)]);
    if(layout.some(t=>t[2]===null))layout=stageLayout(plan,frame);
    if(!layout)return frame;
    return {label:number===27&&i%stages?frame.label.split(' · ')[0]+' · '+MAP_OBJECT_TRACES['industry-tile-134'].frames[i%stages].label:frame.label,...(frame.nativeStep===undefined?{}:{nativeStep:frame.nativeStep}),industryLayout:layout,sources:[...new Set(layout.flatMap(([,,tile])=>tileRecipe(tile).sources))]};
  });
  return {...trace,fixedPreview:true,frames,
    description:'Hotový průmysl je složený z dílů katalogu přesně podle rozložení ve hře.'+(frames.every(f=>f.industryLayout)?'':' Některé stavební stavy zůstávají z původního receptu.'),
    extraSprites:[...new Set([...(trace.extraSprites??[]),...frames.flatMap(f=>f.industryLayout?f.sources:[])])]};
}

/** One frame of a tile (the finished one unless named) as one flat recipe. */
export function tileRecipe(id){
  const [tile,pose=0]=String(id).split(':'),trace=MAP_OBJECT_TRACES[`industry-tile-${tile}`],recipe={...trace,...(trace.frames?.[pose]??trace.frames?.[0])};
  return {...recipe,sources:recipe.sources??[recipe.ground,recipe.sprite].filter(Boolean)};
}

export const composeIndustry=(layout,build,texture)=>
  assembleAirportLayout(layout,tile=>build(tileRecipe(tile),texture,tile),texture);
