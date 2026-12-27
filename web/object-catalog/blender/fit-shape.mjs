// GPL-2.0-only. Fit a shape file (shape.mjs) to the native building sprite.
//   node fit-shape.mjs <shape.json> <out.json> <sprite> key=<catalog id> [ground=<id>] [anchor=x,z] [rounds=12] [only=a,b] [whole=1]
// The ground is left out: the score is about the building alone.
//   outline  pixels drawn by only one of sprite and model / pixels drawn by either
//   inside   colour variance left inside the model's visible faces / total variance,
//            which pulls roof, wall and corner edges onto the drawn ones
// whole=1 fits the ground sprite itself (tiles whose object is part of the ground).
import {readFileSync,writeFileSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {expand,newell} from './shape.mjs';
import {anchorArg,anchorScreen} from './obj-format.mjs';
import {decodePNG} from '../png-rgba.mjs';
import {engineKey} from './engine-climates.mjs';
const C=fileURLToPath(new URL('../../../models/v2/OBJECT-CATALOG-20261101/all-export-10/',import.meta.url));
export const FRAME={left:-96,top:-112,width:192,height:176};
// Climates reuse sprite numbers for different art. This is the sourceClimate
// of the recipes: printing works arctic, copper mine tropic, 129+ Toyland.
const climateOf=n=>n>=129?3:n>=47&&n<=51?2:n>=43&&n<=46?1:undefined;
let tables;
export function rowSprite(key,id){
  tables??={rows:new Map(JSON.parse(readFileSync(C+'catalog.json')).rows.map(r=>[r.id,r])),sprites:Map.groupBy(JSON.parse(readFileSync(C+'sprites.json')),m=>m.id)};
  const row=tables.rows.get(key),climate=key.startsWith('industry-tile-')?climateOf(+key.split('-')[2]):engineKey(key)?.climate,all=tables.sprites.get(id)??[];
  const meta=climate===undefined?row?.sprites.find(m=>m.id===id)??all.find(m=>m.climate===row?.climate)??all[0]:all.find(m=>m.climate===climate);
  if(!meta)throw Error(`Sprite ${id} not found for ${key}`);
  return {...decodePNG(readFileSync(C+meta.file)),meta,id};
}
export function target(sprite,anchor){
  const {left,top,width:W,height:H}=FRAME,[ax,ay]=anchorScreen(anchor),mask=new Uint8Array(W*H),rgb=new Float64Array(W*H*3);
  for(let y=0;y<sprite.height;y++)for(let x=0;x<sprite.width;x++){
    const i=(y*sprite.width+x)*4,fx=x+sprite.meta.offset[0]+ax-left,fy=y+sprite.meta.offset[1]+ay-top;
    if(sprite.rgba[i+3]<250||fx<0||fy<0||fx>=W||fy>=H)continue;
    const o=fy*W+fx;mask[o]=1;for(let k=0;k<3;k++)rgb[o*3+k]=sprite.rgba[i+k];
  }
  return {mask,rgb};
}
export function faceMap(shape){
  const {left,top,width:W,height:H}=FRAME,ids=new Int32Array(W*H).fill(-1),depth=new Float64Array(W*H).fill(-1e9);let n=0;
  for(const part of expand(shape))for(const f of part.faces){
    const N=newell(f);if(N[0]+2*N[1]+N[2]<=1e-9)continue;
    const id=n++,s=f.map(([x,y,z])=>[2*(x-z)-left,x+z-y-top,x+z+2*y]);
    for(let t=1;t+1<s.length;t++){
      const [a,b,c]=[s[0],s[t],s[t+1]],area=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]);if(Math.abs(area)<1e-9)continue;
      const x0=Math.max(0,Math.floor(Math.min(a[0],b[0],c[0]))),x1=Math.min(W-1,Math.ceil(Math.max(a[0],b[0],c[0])));
      const y0=Math.max(0,Math.floor(Math.min(a[1],b[1],c[1]))),y1=Math.min(H-1,Math.ceil(Math.max(a[1],b[1],c[1])));
      for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++){
        const px=x+.5,py=y+.5,u=((b[0]-px)*(c[1]-py)-(c[0]-px)*(b[1]-py))/area,v=((c[0]-px)*(a[1]-py)-(a[0]-px)*(c[1]-py))/area,w=1-u-v;
        if(u<0||v<0||w<0)continue;
        const d=u*a[2]+v*b[2]+w*c[2],o=y*W+x;if(d>depth[o]){depth[o]=d;ids[o]=id;}
      }
    }
  }
  return {ids,n};
}
export function score(shape,T){
  const {ids,n}=faceMap(shape),S=new Float64Array(n*5),all=[0,0,0,0,0];let both=0,only=0,extra=0;
  for(let o=0;o<ids.length;o++){
    const m=T.mask[o],i=ids[o];
    if(m&&i>=0){both++;let q=0;for(let k=0;k<3;k++){const v=T.rgb[o*3+k];S[i*5+k]+=v;all[k]+=v;q+=v*v;}S[i*5+3]+=q;S[i*5+4]++;all[3]+=q;all[4]++;}
    else if(m)only++;else if(i>=0)extra++;
  }
  let sse=0;for(let i=0;i<n;i++){const c=S[i*5+4];if(c)sse+=S[i*5+3]-(S[i*5]**2+S[i*5+1]**2+S[i*5+2]**2)/c;}
  const sst=all[4]?all[3]-(all[0]**2+all[1]**2+all[2]**2)/all[4]:1,union=both+only+extra||1;
  const outline=(only+extra)/union,inside=sst>0?sse/sst:0;
  return {cost:outline+.35*inside,iou:+(both/union).toFixed(4),inside:+inside.toFixed(4),missing:only,extra};
}
function knobs(shape,only){
  const out=[];
  shape.parts.forEach((p,i)=>{
    if(p.lock===true||only&&!only.has(p.name)&&!only.has(p.id))return;
    const locked=new Set(p.lock??[]),add=(field,k,steps)=>{if(!locked.has(field)&&!locked.has(field+'.'+'xyz'[k]))out.push({i,field,k,steps});};
    for(const field of ['lo','hi','a','b','c'])if(p[field]&&!(p.on!==undefined&&(field==='lo'||field==='hi')))for(let k=0;k<3;k++){
      if(k===1&&(field==='lo'||field==='a')&&p[field][1]===0||p.on!==undefined&&k===1)continue;
      // Upright cylinders and bars stay upright: a and b move together.
      if(field==='b'&&k!==1&&p.a&&p.a[0]===p.b[0]&&p.a[2]===p.b[2])continue;
      add(field,k,[1,.5,.25]);
    }
    for(const [field,steps] of [['ridge',[1,.5]],['rise',[1,.5]],['r',[.5,.1]],['r2',[.5,.1]],['w',[.1,.05]],['over',[.25]]])if(typeof p[field]==='number')add(field,null,steps);
    if(p.lo&&p.on===undefined&&!locked.has('move'))for(let k=0;k<3;k+=2)out.push({i,field:'move',k,steps:[1,.5]});
  });
  return out;
}
function nudge(shape,{i,field,k},d){
  const s=structuredClone(shape),p=s.parts[i],r=v=>+v.toFixed(3);
  if(field==='move'){p.lo[k]=r(p.lo[k]+d);p.hi[k]=r(p.hi[k]+d);}
  else if(k===null)p[field]=r(p[field]+d);
  else{const up=field==='a'&&k!==1&&p.b&&p.a[0]===p.b[0]&&p.a[2]===p.b[2];p[field][k]=r(p[field][k]+d);if(up)p.b[k]=p.a[k];}
  if(p.lo&&p.on===undefined){if([0,1,2].some(j=>p.hi[j]<p.lo[j]+(j===1?0:.25)))return null;if(!p.free&&[0,2].some(j=>p.lo[j]<-.25||p.hi[j]>16.25))return null;}
  if(!p.free)for(const f of ['a','b','c'])if(p[f]&&[0,2].some(j=>p[f][j]<0||p[f][j]>16))return null;
  if((p.r??1)<.1||(p.r2??0)<0||(p.w??1)<.05||(p.over??0)<0||(p.rise??1)<.25||p.ridge!==undefined&&p.on===undefined&&p.ridge<=p.hi[1]||p.lo?.[1]<0)return null;
  return s;
}
export function fit(shape,T,{rounds=12,only}={}){
  let best=score(shape,T);
  for(let r=0;r<rounds;r++){
    let moved=false;
    for(const knob of knobs(shape,only))for(const step of knob.steps)for(const d of [-step,step])for(;;){
      const next=nudge(shape,knob,d);if(!next)break;
      const got=score(next,T);if(got.cost>=best.cost-1e-5)break;
      shape=next;best=got;moved=true;
    }
    if(!moved)break;
  }
  return {shape,best};
}
if(process.argv[1]===fileURLToPath(import.meta.url)){
  const {anchor,rest}=anchorArg(process.argv.slice(2)),opt=Object.fromEntries(rest.filter(a=>a.includes('=')).map(a=>a.split('='))),[file,out,sprite]=rest.filter(a=>!a.includes('='));
  const shape=JSON.parse(readFileSync(file)),T=target(rowSprite(opt.key,+sprite),anchor);
  console.log('start',JSON.stringify(score(shape,T)));
  const got=fit(shape,T,{rounds:+(opt.rounds??12),only:opt.only&&new Set(opt.only.split(','))});
  writeFileSync(out,'{"parts":[\n '+got.shape.parts.map(p=>JSON.stringify(p)).join(',\n ')+'\n]}\n');
  console.log('best ',JSON.stringify(got.best),path.basename(out));
}
