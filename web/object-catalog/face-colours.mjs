// GPL-2.0-only. What colour does each face of each recipe row actually sample?
//
// Grouping by normal alone is useless: one recipe builds several boxes, so the
// "+x" faces of a block, a cornice and two wings all land in one bucket and its
// average means nothing. Every face carries the recipe row that made it, so this
// groups by row AND face and reports the pixels each one really reads.
import {readFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';

/** Catalog normal (nx,ny,nz) maps to world (nz,nx,ny); name the six faces. */
function faceName(n){
  const w=[n[2],n[0],n[1]];
  if(w[2]>0.9)return 'top';if(w[2]<-0.9)return 'bottom';
  if(w[0]>0.9)return '+x left';if(w[0]<-0.9)return '-x rear-left';
  if(w[1]>0.9)return '+y right';if(w[1]<-0.9)return '-y rear-right';
  return 'slope';
}

/** Grey means the three channels sit close together; brick does not. */
const grey=([r,g,b])=>Math.max(r,g,b)-Math.min(r,g,b)<25;

/**
 * An OpenGFX facade is never one colour: grey masonry carries brick framing and
 * blue glass. A single average of it lands on a muddy brown that describes
 * nothing, so report what the face is actually made of instead.
 */
function composition(histogram){
  const total=[...histogram.values()].reduce((n,v)=>n+v,0);
  if(!total)return {grey_share:0,top:[]};
  let greyPixels=0;
  for(const [key,count] of histogram)if(grey(key.split(',').map(Number)))greyPixels+=count;
  const top=[...histogram].sort((a,b)=>b[1]-a[1]).slice(0,3)
    .map(([key,count])=>`${key} ${Math.round(count/total*100)}%`);
  return {grey_share:Number((greyPixels/total).toFixed(3)),top};
}

export async function faceColours(study,modelFile){
  study=path.resolve(study);
  const model=JSON.parse(await readFile(path.join(study,modelFile)));
  const atlas=decodePNG(await readFile(path.join(study,'atlas.png')));
  const groups=new Map();
  for(const [index,part] of model.parts.entries()){
    if(!part.rows)continue; // The ground tile carries no recipe row.
    for(let i=0;i<part.indices.length;i+=3){
      const t=[part.indices[i],part.indices[i+1],part.indices[i+2]];
      const key=`${part.rows[t[0]]}|${faceName(part.normals[t[0]])}`;
      const p=t.map(j=>part.positions[j]);
      const u=[p[1][0]-p[0][0],p[1][1]-p[0][1],p[1][2]-p[0][2]],v=[p[2][0]-p[0][0],p[2][1]-p[0][1],p[2][2]-p[0][2]];
      const area=Math.hypot(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0])/2;
      if(!groups.has(key))groups.set(key,{part:index,row:part.rows[t[0]],face:faceName(part.normals[t[0]]),
        hidden:Boolean(part.hidden?.[t[0]]),weight:0,rgb:[0,0,0],opaque:0,samples:0,histogram:new Map()});
      const g=groups.get(key),N=6;
      for(let a=0;a<=N;a++)for(let b=0;a+b<=N;b++){
        const w0=a/N,w1=b/N,w2=1-w0-w1;
        const uu=w0*part.uv0[t[0]][0]+w1*part.uv0[t[1]][0]+w2*part.uv0[t[2]][0];
        const vv=w0*part.uv0[t[0]][1]+w1*part.uv0[t[1]][1]+w2*part.uv0[t[2]][1];
        const ax=Math.max(0,Math.min(atlas.width-1,Math.floor(uu*atlas.width)));
        const ay=Math.max(0,Math.min(atlas.height-1,Math.floor(vv*atlas.height)));
        const s=(ay*atlas.width+ax)*4;
        g.samples++;
        if(atlas.rgba[s+3]===0)continue; // Overhang beyond the drawing; it is not painted.
        g.opaque++;g.weight+=area;
        for(let k=0;k<3;k++)g.rgb[k]+=atlas.rgba[s+k]*area;
        const key=`${atlas.rgba[s]},${atlas.rgba[s+1]},${atlas.rgba[s+2]}`;
        g.histogram.set(key,(g.histogram.get(key)||0)+1);
      }
    }
  }
  return [...groups.values()].map(({histogram,...g})=>({...g,
    rgb:g.weight?g.rgb.map(v=>Math.round(v/g.weight)):[0,0,0],
    transparent_share:g.samples?Number(((g.samples-g.opaque)/g.samples).toFixed(3)):0,
    ...composition(histogram)}))
    .sort((a,b)=>a.row-b.row||a.face.localeCompare(b.face));
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length!==4){console.error('Usage: node web/object-catalog/face-colours.mjs <study-dir> <model.json>');process.exitCode=1;}
  else{
    const rows=await faceColours(process.argv[2],process.argv[3]);
    console.log('řádek stěna           skrytá šedých  nejčastější barvy');
    for(const g of rows)console.log(
      String(g.row).padStart(4),' ',g.face.padEnd(14),(g.hidden?'ano':'ne').padEnd(6),
      String(Math.round(g.grey_share*100)+'%').padStart(5),'  ',g.top.join('  '));
  }
}
