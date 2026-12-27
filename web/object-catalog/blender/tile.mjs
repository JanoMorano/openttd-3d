// GPL-2.0-only. Work bench for one industry tile (no Blender needed).
//   node tile.mjs prep <N> <dir>                 native drawing with a ground grid, current catalog model, stages
//   node tile.mjs view <N> <dir> <shape.json> [sprite=] [ground=]  four yaws, mismatch, score
//   node tile.mjs score <N>...                   building-only score of the current catalog models
// Coordinates: x,z 0..16 on the tile, y up in screen pixels;
// screen = (2x-2z, x+z-y). Yaws 0..3 are quarter turns; 0 is the native view.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {expand,rearSwatches,hiddenFill} from './shape.mjs';
import {FRAME,rowSprite,target} from './fit-shape.mjs';
import {anchorFromOrigin,anchorScreen,shiftParts} from './obj-format.mjs';
import {encodePNG} from '../png-rgba.mjs';
import {render,enlarge,strip} from '../iso-render.mjs';

const root=fileURLToPath(new URL('../../../',import.meta.url));
let M;
/** The four construction stages of a tile from industry_land.h. */
export function stages(gfx){
  if(!M){
    const lines=readFileSync(root+'src/table/industry_land.h','utf8').split('\n'),start=lines.findIndex(l=>l.includes('_industry_draw_tile_data[NEW'));M=[];
    for(const l of lines.slice(start+1)){const m=l.replace(/\s*\|\s*\([^)]*\)/g,'').match(/^\s*M\(\s*(\w+),\s*\w+,\s*(\w+),\s*\w+,\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+),\s*(\d+)/);
      if(m)M.push(m.slice(1).map(v=>/^0x/.test(v)?parseInt(v,16):/^-?\d+$/.test(v)?+v:v));if(M.length===700)break;}
  }
  return M.slice(gfx*4,gfx*4+4).map(([ground,sprite,dx,dy,sx,sy,sz])=>({ground:ground==='SPR_FLAT_BARE_LAND'?3924:ground,sprite,origin:[dx,dy],extent:[sx,sy,sz]}));
}
export function nativePicture(key,ground,sprite,anchor){
  const {left,top,width,height}=FRAME,rgba=Buffer.alloc(width*height*4);
  for(const [id,[ox,oy]] of [[ground,[0,0]],[sprite,anchorScreen(anchor)]]){if(!id)continue;const s=rowSprite(key,id);
    for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){const i=(y*s.width+x)*4,fx=x+s.meta.offset[0]+ox-left,fy=y+s.meta.offset[1]+oy-top;
      if(s.rgba[i+3]>=250&&fx>=0&&fy>=0&&fx<width&&fy<height)s.rgba.copy(rgba,(fy*width+fx)*4,i,i+4);}}
  return {...FRAME,rgba};
}
/** Building pixels only: outline IoU and exactly right pixels over the union. */
export function buildingScore(model,atlas,T){
  const solid={...model,parts:model.parts.filter(p=>!/(^|:|-)ground$/.test(p.name))},v=render(solid,atlas,FRAME,{sy:32});let both=0,union=0,same=0;
  for(let o=0;o<T.mask.length;o++){const n=T.mask[o],m=v.rgba[o*4+3]>0;if(n||m)union++;if(n&&m){both++;if([0,1,2].every(k=>v.rgba[o*4+k]===T.rgb[o*3+k]))same++;}}
  return {building_iou:+(both/union).toFixed(3),building_exact:+(same/union).toFixed(3)};
}
export async function catalogModel(key,frame=0){
  const {MAP_OBJECT_TRACES}=await import('../map-object-traces.mjs'),{traceMapObject,textureMaterialObject,slopedGroundObject}=await import('../sprite-trace-export.mjs');
  const t=MAP_OBJECT_TRACES[key],r={...t,...t.frames?.[frame]},cache=new Map(),load=id=>{if(!cache.has(id))cache.set(id,rowSprite(key,id));return cache.get(id);};
  return (r.material?textureMaterialObject:r.groundSlope!==undefined?slopedGroundObject:traceMapObject)(r,load,'atlas');
}
export async function shapeModel(key,shape,sprite,ground,anchor){
  const {traceMapObject}=await import('../sprite-trace-export.mjs'),{objToParts}=await import('./obj-format.mjs');
  const byName=new Map();for(const p of expand(shape))byName.set(p.name,[...(byName.get(p.name)??[]),...p.faces]);
  const text=[];let n=1;for(const [name,faces] of byName){text.push('o '+name);for(const f of faces){for(const v of f)text.push('v '+v.map(c=>c.toFixed(6)).join(' '));text.push('f '+f.map(()=>n++).join(' '));}}
  const parts=shiftParts(objToParts(text.join('\n')),anchor),cache=new Map(),load=id=>{if(!cache.has(id))cache.set(id,rowSprite(key,id));return cache.get(id);};
  return traceMapObject({sprite,ground,anchor,uvDensity:6,samplePixelCells:true,holes:'ground',preciseGround:true,read:()=>({}),surfaceSwatches:rearSwatches(shape),surfaceFill:hiddenFill(shape),parts:()=>parts},load,'atlas');
}
const crop=(im,box)=>{const [l,t,r,b]=box,w=r-l,h=b-t,rgba=Buffer.alloc(w*h*4,255);for(let y=0;y<h;y++)for(let x=0;x<w;x++){const i=((y+t)*im.width+x+l)*4;if(im.rgba[i+3])im.rgba.copy(rgba,(y*w+x)*4,i,i+4);}return {width:w,height:h,rgba};};
const bounds=ims=>{let b=[FRAME.width,FRAME.height,0,0];for(const im of ims)for(let y=0;y<im.height;y++)for(let x=0;x<im.width;x++)if(im.rgba[(y*im.width+x)*4+3])b=[Math.min(b[0],x),Math.min(b[1],y),Math.max(b[2],x+1),Math.max(b[3],y+1)];return [Math.max(0,b[0]-2),Math.max(0,b[1]-2),Math.min(FRAME.width,b[2]+2),Math.min(FRAME.height,b[3]+2)];};
const sheet=(file,ims,scale)=>{const b=bounds(ims);writeFileSync(file,encodePNG(enlarge(strip(ims.map(i=>crop(i,b)),4),scale)));return b;};
const yaws=({model,atlas})=>[0,1,2,3].map(azimuth=>render(model,atlas,FRAME,{azimuth,sy:32}));

// Not a top-level await: the catalog traces import this module back.
if(process.argv[1]===fileURLToPath(import.meta.url))(async()=>{
  const [cmd,...args]=process.argv.slice(2),opt=Object.fromEntries(args.filter(a=>a.includes('=')).map(a=>a.split('='))),[N,dir,file]=args.filter(a=>!a.includes('='));
  const setup=n=>{const f=stages(+n)[3],ground=+(opt.ground??f.ground),sprite=+(opt.sprite??f.sprite),origin=opt.origin?opt.origin.split(',').map(Number):f.origin;return {key:'industry-tile-'+n,ground,sprite,origin,anchor:anchorFromOrigin(...origin),extent:f.extent};};
  if(cmd==='score'){
    for(const n of args.filter(a=>!a.includes('='))){const s=setup(n);try{const {model,atlas}=await catalogModel(s.key);
      console.log(n,JSON.stringify(s.sprite?buildingScore(model,atlas,target(rowSprite(s.key,s.sprite),s.anchor)):'no building sprite'),`sprite=${s.sprite} ground=${s.ground}`);}catch(e){console.log(n,'ERR',e.message.slice(0,90));}}
  }else{
    const s=setup(N);mkdirSync(dir,{recursive:true});const nat=nativePicture(s.key,s.ground,s.sprite,s.anchor);
    if(cmd==='prep'){
      const only=nativePicture(s.key,0,s.sprite,s.anchor),K=8,b=bounds([nat]),big=enlarge(crop(nat,b),K),put=(x,y,c)=>{x=Math.round(x);y=Math.round(y);if(x>=0&&y>=0&&x<big.width&&y<big.height)big.rgba.set([...c,255],(y*big.width+x)*4);};
      for(let g=0;g<=16;g+=4)for(let t=0;t<=16;t+=.03)for(const [x,z,c] of [[g,t,[255,0,255]],[t,g,[0,255,255]]])put((2*(x-z)-FRAME.left-b[0])*K,(x+z-FRAME.top-b[1])*K,c);
      writeFileSync(path.join(dir,'grid.png'),encodePNG(big));
      let now='none';try{const m=await catalogModel(s.key);sheet(path.join(dir,'catalog.png'),[nat,...yaws(m)],3);now=s.sprite?buildingScore(m.model,m.atlas,target(rowSprite(s.key,s.sprite),s.anchor)):now;}catch(e){now='ERR '+e.message;}
      sheet(path.join(dir,'native.png'),[nat,only],5);
      const sp=s.sprite?rowSprite(s.key,s.sprite):null;
      console.log(JSON.stringify({...s,catalog:now,stages:stages(+N),sprite_offset:sp?.meta.offset,sprite_size:sp&&[sp.width,sp.height],grid:`grid.png is ${K}x; pixel (px,py) = screen (px/${K}+${FRAME.left+b[0]}, py/${K}+${FRAME.top+b[1]}); magenta lines x=0,4..16, cyan z=0,4..16 on the ground`}));
    }else{
      const shape=JSON.parse(readFileSync(file)),m=await shapeModel(s.key,shape,s.sprite,s.ground,s.anchor),T=target(rowSprite(s.key,s.sprite),s.anchor),views=yaws(m),base=path.basename(file,'.json');
      const v0=render({...m.model,parts:m.model.parts.filter(p=>p.name!=='ground')},m.atlas,FRAME,{sy:32}),diff={...FRAME,rgba:Buffer.alloc(FRAME.width*FRAME.height*4)};
      for(let o=0;o<T.mask.length;o++){const a=T.mask[o],c=v0.rgba[o*4+3]>0,same=a&&c&&[0,1,2].every(k=>v0.rgba[o*4+k]===T.rgb[o*3+k]),q=a&&c?(same?[170,170,170]:[240,200,0]):a?[220,0,0]:c?[0,80,255]:null;if(q)diff.rgba.set([...q,255],o*4);}
      sheet(path.join(dir,base+'-views.png'),[nat,...views,diff],3);
      console.log(JSON.stringify({...buildingScore(m.model,m.atlas,T),triangles:m.model.parts.reduce((n,p)=>n+p.indices.length/3,0),views:base+'-views.png: native, yaw 0,1,2,3, mismatch (red = only native, blue = only model, yellow = wrong colour)'}));
    }
  }
})();
