// GPL-2.0-only. Shapes that cover several tiles or need more than one sprite:
// mines with relief, the oil rig, fountains whose body is in the ground sprite.
//   node scene.mjs prep <industry-N|industry-tile-N> <dir>
//   node scene.mjs view <industry-N|industry-tile-N> <dir> <shape.json> [stage=0..3]
// Same coordinates as tile.mjs, but x,z run over the whole scene. A part may
// carry source:"all" (default, everything drawn), "ground" or "sprite" (only
// the ground or building sprites), and from:<stage> (first stage it exists in).
// Moving equipment has steps:[...] and may take its picture from a named source
// of that step (see STEPS): the sugar in the sieve, the falling grains, the pile.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {expand,patchPixels,resolve as resolvedParts} from './shape.mjs';
import {stages} from './tile.mjs';
import {anchorFromOrigin,split} from './obj-format.mjs';
import {nativeLayouts} from '../native-layouts.mjs';
import {isStructure,structureLayers,structureTiles} from './structures.mjs';

/** Tiles of a scene as [x,z,gfx] in trace units. */
export const sceneTiles=(id,layout=0)=>isStructure(id)?structureTiles(id):id.startsWith('industry-tile-')?[[0,0,+id.split('-')[2]]]:
  nativeLayouts(+id.split('-')[1])[layout].map(([x,y,tile])=>[16*y,16*x,tile]);

// Child sprites of the resting pose (industry_cmd.cpp): [sprite,px,py] is the
// parent's offset plus the AddChildSpriteScreen position, before the child's own offset.
const CHILDREN={
  143:[[4718,-29,-120],[4717,-36,-78]], // press, then its holder
  165:[[4767,-16,4],[4766,-32,-6]],     // shovel, then the drill
};

// Equipment that moves: per step the child sprites by source name, as in CHILDREN.
// IndustryDrawSugarMine draws the sieve at x=4..12 with its load, the falling
// sugar and the pile. The drawing foreshortens the sieve more than our camera,
// so its load is taken 4 px lower to land on the sugar inside the drum. A grain
// is one pixel; its hidden sides take their white from the load listed with it.
const STEPS={174:{
  0:{},
  10:{load:[[4775,-28,-90]],cloud:[[4787,-24,-53],[4775,-28,-90]]},
  26:{load:[[4776,-28,-90]],cloud:[[4785,-24,-53],[4776,-28,-90]],pile:[[4781,-15,-24]]},
  52:{load:[[4778,-24,-90]],cloud:[[4787,-24,-53],[4778,-24,-90]],pile:[[4783,-22,-28]]},
  84:{pile:[[4783,-22,-28]]},
},
  // Toy press: clay rides in, the stamp comes down, a duck rides out.
  143:{10:{toy:[[4719,-4,-15]]},23:{toy:[[4719,-22,-6]]},30:{toy:[[4720,-20,-20]]},47:{toy:[[4720,-34,-13]]},49:{}},
  // Toffee quarry: the drill slides out along its axis, partly behind the toffee.
  165:{0:{tip:[[4767,-16,4]]},4:{tip:[[4767,-18,6]]},8:{tip:[[4767,-26,14]]},12:{tip:[[4767,-19,7]]}},
};
// How far a step moves one of the CHILDREN on screen.
const SHIFTS={143:{23:{4718:[0,6]},30:{4718:[0,29]}},165:{4:{4767:[-2,2]},8:{4767:[-10,10]},12:{4767:[-3,3]}}};
const child=([id,px,py],x,z)=>[id,x+(py+px/2)/2,z+(py-px/2)/2];

/** Sprites drawn at a stage, back to front: {ground,sprite} lists of [id,x,z]. */
export function sceneLayers(tiles,stage=3,step){
  if(isStructure(tiles[0][2]))return structureLayers(tiles[0][2],stage);
  const out={ground:[],sprite:[]},moving={};
  for(const [x,z,gfx] of [...tiles].sort((a,b)=>a[0]+a[1]-b[0]-b[1])){
    const s=stages(gfx)[stage],[ax,az]=anchorFromOrigin(...s.origin);
    if(s.ground)out.ground.push([s.ground,x,z]);
    if(s.sprite)out.sprite.push([s.sprite,x+ax,z+az]);
    if(stage===3)for(const [id,px,py] of CHILDREN[gfx]??[]){const [u,v]=SHIFTS[gfx]?.[step]?.[id]??[0,0];out.sprite.push(child([id,px+u,py+v],x,z));}
    for(const [name,list] of Object.entries(STEPS[gfx]?.[step]??{}))moving[name]=list.map(c=>child(c,x,z));
  }
  return {...out,...moving,all:[...out.ground,...out.sprite,...Object.values(moving).flat()]};
}

// One mesh per name, source and span of stages; the key names it in Blender.
const span=p=>[p.source??'all',p.from??0,p.until??3,p.name,...(p.steps?[p.steps.join()]:[])].join('|');
/** The shape as uniquely named parts, ready for build_tiles.py. */
export const sceneMeshes=shape=>{
  const out=new Map();
  for(const [key,parts] of Object.entries(Object.groupBy(resolvedParts(shape),p=>span(p))))out.set(key,parts.flatMap(p=>expand({parts:[p]})[0].faces).flatMap(split));
  return out;
};

/** Recipe frame of a scene; `meshes` are the installed Blender parts, else the shape is expanded here. */
export function sceneRecipe(shape,tiles,stage=3,{meshes=sceneMeshes(shape),swap={},step}={}){
  const layers=sceneLayers(tiles,stage,step),components=[],byKey=new Map(resolvedParts(shape).map(p=>[span(p),p]));
  for(const source of ['ground','all','sprite',...Object.keys(layers).filter(k=>!['ground','all','sprite'].includes(k))]){
    const parts=new Map(),surfaceSwatches={},surfaceFill={};
    for(const [key,faces] of meshes){
      const [from,first,last,,steps]=key.split('|'),p=byKey.get(key);
      if(!p)throw Error('Scene mesh without a part: '+key);
      if(from!==source||stage<+first||stage>+last||steps&&!steps.split(',').includes(String(step)))continue;
      parts.set(p.name,[...(parts.get(p.name)??[]),...faces]);
      if(p.rear)surfaceSwatches[p.name]={pixels:patchPixels(p.rear)};
      if(p.fill)parts.get(p.name).forEach((_,i)=>surfaceFill[`${p.name}-f${i}`]=patchPixels(p.fill));
    }
    if(!parts.size)continue;
    const list=[...parts].map(([name,faces])=>({kind:'mesh',name,faces}));
    components.push({layers:layers[source].map(([id,x,z])=>[swap[id]??id,x,z]),anchor:[0,0],uvDensity:shape.uvDensity??6,samplePixelCells:true,holes:'ground',
      read:()=>({}),surfaceSwatches,surfaceFill,parts:()=>list});
  }
  const sources=[...new Set(layers.all.map(([id])=>swap[id]??id))];
  // A single tile keeps its native ground; whole scenes model their own relief.
  const flat=tiles.length===1&&!resolvedParts(shape).some(p=>p.type==='terrain')?{ground:layers.ground[0][0],preciseGround:true}:{};
  return {...flat,components,sources};
}

if(process.argv[1]===fileURLToPath(import.meta.url)){
  const {rowSprite}=await import('./fit-shape.mjs'),{render,enlarge,strip}=await import('../iso-render.mjs'),{encodePNG}=await import('../png-rgba.mjs');
  const [cmd,id,dir,file]=process.argv.slice(2).filter(a=>!a.includes('=')),opt=Object.fromEntries(process.argv.slice(2).filter(a=>a.includes('=')).map(a=>a.split('=')));
  const tiles=sceneTiles(id),cache=new Map(),load=n=>{if(!cache.has(n))cache.set(n,rowSprite(id,n));return cache.get(n);};
  const X=Math.max(...tiles.map(t=>t[0]+16)),Z=Math.max(...tiles.map(t=>t[1]+16));
  /** Everything the game draws, in a frame around it. */
  const native=layers=>{
    const at=layers.map(([n,x,z])=>{const s=load(n);return {s,l:s.meta.offset[0]+2*(x-z),t:s.meta.offset[1]+x+z};});
    const left=Math.min(...at.map(a=>a.l)),top=Math.min(...at.map(a=>a.t)),width=Math.max(...at.map(a=>a.l+a.s.width))-left,height=Math.max(...at.map(a=>a.t+a.s.height))-top,rgba=Buffer.alloc(width*height*4);
    for(const {s,l,t} of at)for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){const i=(y*s.width+x)*4;if(s.rgba[i+3]>=250)s.rgba.copy(rgba,((y+t-top)*width+x+l-left)*4,i,i+4);}
    return {left,top,width,height,rgba};
  };
  const white=im=>{const rgba=Buffer.alloc(im.width*im.height*4,255);for(let i=0;i<rgba.length;i+=4)if(im.rgba[i+3])im.rgba.copy(rgba,i,i,i+4);return {width:im.width,height:im.height,rgba};};
  const trim=im=>{let b=[im.width,im.height,0,0];for(let y=0;y<im.height;y++)for(let x=0;x<im.width;x++)if(im.rgba[(y*im.width+x)*4+3])b=[Math.min(b[0],x),Math.min(b[1],y),Math.max(b[2],x+1),Math.max(b[3],y+1)];
    const [l,t,r,q]=b,w=r-l,h=q-t,rgba=Buffer.alloc(w*h*4);for(let y=0;y<h;y++)im.rgba.copy(rgba,y*w*4,((y+t)*im.width+l)*4,((y+t)*im.width+r)*4);return {width:w,height:h,rgba};};
  const pad=(im,w,h)=>{const rgba=Buffer.alloc(w*h*4,255),ox=(w-im.width)>>1,oy=h-im.height;for(let y=0;y<im.height;y++)im.rgba.copy(rgba,((y+oy)*w+ox)*4,y*im.width*4,(y+1)*im.width*4);return {width:w,height:h,rgba};};
  mkdirSync(dir,{recursive:true});
  if(cmd==='prep'){
    const K=X+Z>70?5:8,info={tiles,size:[X,Z],stages:{}};
    for(let s=0;s<4;s++){
      const L=sceneLayers(tiles,s),im=native(L.all);
      writeFileSync(path.join(dir,`stage${s}.png`),encodePNG(enlarge(white(im),3)));
      info.stages[s]={all:{offset:[im.left,im.top],size:[im.width,im.height]},...Object.fromEntries(['ground','sprite'].filter(k=>L[k].length).map(k=>{const q=native(L[k]);return [k,{offset:[q.left,q.top],size:[q.width,q.height]}];})),
        same_as_finished:JSON.stringify(L)===JSON.stringify(sceneLayers(tiles,3)),building_sprites:L.sprite};
      if(s!==3)continue;
      const big=enlarge(white(im),K),put=(x,y,c)=>{x=Math.round(x);y=Math.round(y);if(x>=0&&y>=0&&x<big.width&&y<big.height)big.rgba.set([...c,255],(y*big.width+x)*4);};
      for(const [max,other,swap] of [[X,Z,false],[Z,X,true]])for(let g=0;g<=max;g+=8)for(let t=0;t<=other;t+=.05){const [x,z]=swap?[t,g]:[g,t];if(g%16&&Math.floor(t/2)%2)continue;put((2*(x-z)-im.left)*K,(x+z-im.top)*K,swap?[0,255,255]:[255,0,255]);}
      writeFileSync(path.join(dir,'grid.png'),encodePNG(big));
      if(L.sprite.length&&L.ground.length){const g=native(L.ground);writeFileSync(path.join(dir,'ground-only.png'),encodePNG(enlarge(white(g),3)));writeFileSync(path.join(dir,'sprite-only.png'),encodePNG(enlarge(white(native(L.sprite)),3)));}
      info.grid=`grid.png is ${K}x; its pixel (px,py) = screen (px/${K}+${im.left}, py/${K}+${im.top}); magenta lines x=const, cyan z=const, solid = tile border, dashed = every 8`;
    }
    console.log(JSON.stringify(info,null,1));
  }else{
    const {traceMapObject}=await import('../sprite-trace-export.mjs');
    const stage=+(opt.stage??3),step=opt.step&&+opt.step,shape=JSON.parse(readFileSync(file)),{model,atlas}=traceMapObject(sceneRecipe(shape,tiles,stage,{step}),load,'atlas');
    const nat=native(sceneLayers(tiles,stage,step).all),R=X+Z+60,F={left:-R,top:-R/2-110,width:2*R,height:R+190};
    const centred={...model,parts:model.parts.map(p=>({...p,positions:p.positions.map(([x,y,z])=>[x-X/32+.5,y,z-Z/32+.5])}))};
    const views=[0,1,2,3].map(azimuth=>trim(render(centred,atlas,F,{azimuth,sy:32}))),front=render(model,atlas,nat,{sy:32});
    const diff={...nat,rgba:Buffer.alloc(nat.rgba.length)};let both=0,union=0,same=0;
    for(let o=0;o<nat.rgba.length;o+=4){const a=nat.rgba[o+3]>0,c=front.rgba[o+3]>0;if(!a&&!c)continue;const e=a&&c&&nat.rgba.readUInt32BE(o)===front.rgba.readUInt32BE(o);union++;both+=a&&c;same+=e;diff.rgba.set([...(a&&c?e?[170,170,170]:[240,200,0]:a?[220,0,0]:[0,80,255]),255],o);}
    const cells=[trim(nat),...views,trim(diff)],w=Math.max(...cells.map(c=>c.width)),h=Math.max(...cells.map(c=>c.height)),K=w>200?2:3;
    const base=path.basename(file,'.json')+(stage===3?'':'-stage'+stage)+(step===undefined?'':'-step'+step),rows=[cells.slice(0,3),cells.slice(3)].map(r=>strip(r.map(c=>pad(white(c),w,h)),4)),gap=Buffer.alloc(rows[0].width*4*4);
    writeFileSync(path.join(dir,base+'-views.png'),encodePNG(enlarge({width:rows[0].width,height:2*h+4,rgba:Buffer.concat([rows[0].rgba,gap,rows[1].rgba])},K)));
    console.log(JSON.stringify({outline_iou:+(both/union).toFixed(3),exact_pixels:+(same/union).toFixed(3),triangles:model.parts.reduce((n,p)=>n+p.indices.length/3,0),atlas:[atlas.width,atlas.height],
      views:base+'-views.png: top row native, yaw 0, yaw 1; bottom row yaw 2, yaw 3, mismatch (red only native, blue only model, yellow wrong colour)'}));
  }
}
