// Catalog-only quarter authoring. Existing box modules stay closed after clipping.
import {composeFacades} from './facade-model.js';
export function segmentAt(x,z){return x<.5?(z<.5?4:1):(z<.5?3:2);}
export function screenSegment(x,y,cx,cy){const dx=x-cx,dy=(y-cy)*2;return Math.abs(dx)>Math.abs(dy)?(dx<0?1:3):(dy<0?4:2);}
const right=q=>q===2||q===3,front=q=>q===1||q===2;
function cut(model,q,slot,destination=q){
  const result=[];
  for(const p of model.parts){
    if(p.instance||p.positions.length%24)throw Error('Editor vyžaduje uzavřené konstrukční moduly.');
    const out={positions:[],normals:[],uv0:[],colours:[],indices:[],segment:destination,texture_slot:slot};
    for(let box=0;box<p.positions.length;box+=24){
      const points=p.positions.slice(box,box+24),low=[0,1,2].map(k=>Math.min(...points.map(v=>v[k]))),high=[0,1,2].map(k=>Math.max(...points.map(v=>v[k])));
      let belongs=true;
      for(const [axis,positive] of [[0,right(q)],[2,front(q)]]){
        const a=.5-low[axis],b=high[axis]-.5;
        // Keep a small roof/cornice overhang with its parent volume. A literal
        // cut would strand a narrow strip above the neighbouring wing.
        if(a>0&&b>0&&Math.min(a,b)<.02&&Math.min(a,b)/(a+b)<.1){if(positive!==(b>a))belongs=false;}
        else if(positive)low[axis]=Math.max(low[axis],.5);else high[axis]=Math.min(high[axis],.5);
      }
      if(!belongs)continue;
      if(high.some((v,k)=>v-low[k]<=1e-9))continue;
      const mx=right(q)!==right(destination),mz=front(q)!==front(destination),flip=mx!==mz;
      for(let f=0;f<6;f++){
        const start=box+f*4,a=p.positions[start],u=p.positions[start+1].map((v,k)=>v-a[k]),v=p.positions[start+3].map((v,k)=>v-a[k]),u2=u.reduce((s,v)=>s+v*v,0),v2=v.reduce((s,v)=>s+v*v,0),offset=out.positions.length;
        for(let c=0;c<4;c++){
          const old=p.positions[start+c],position=old.map((x,k)=>Math.max(low[k],Math.min(high[k],x))),delta=position.map((x,k)=>x-a[k]);
          const s=delta.reduce((n,x,k)=>n+x*u[k],0)/u2,t=delta.reduce((n,x,k)=>n+x*v[k],0)/v2;
          const interpolate=field=>p[field][start].map((x,k)=>s>=t?x+(s-t)*(p[field][start+1][k]-x)+t*(p[field][start+2][k]-x):x+s*(p[field][start+2][k]-x)+(t-s)*(p[field][start+3][k]-x));
          const normal=[...p.normals[start+c]];if(mx){position[0]=1-position[0];normal[0]*=-1;}if(mz){position[2]=1-position[2];normal[2]*=-1;}
          out.positions.push(position);out.normals.push(normal);out.uv0.push(interpolate('uv0'));out.colours.push(interpolate('colours'));
        }
        for(const triangle of [[0,1,2],[0,2,3]]){if(flip)triangle.reverse();for(const i of triangle)out.indices.push(offset+i);}
      }
    }
    if(out.positions.length)result.push(out);
  }
  return result;
}
export function composeSegments(target,source,segment){
  if(![1,2,3,4].includes(segment))throw Error('Neplatný zdrojový segment.');
  const bounds=[0,1].map(end=>[0,1,2].map(k=>Math[end?'max':'min'](target.preview_bounds[end][k],source.preview_bounds[end][k])));
  return {...target,parts:[...cut(target,1,0),...cut(target,2,0),...cut(target,3,0),...cut(source,segment,1,4)],preview_bounds:bounds,segment_choice:{source_segment:segment,target_segment:4}};
}
export function composePairs(target,sources,pairs){
  if(!pairs.length||pairs.length>2||pairs.some(p=>![1,2,3,4].includes(p.from)||![1,2,3,4].includes(p.to)))throw Error('Vyber jeden nebo dva platné páry segmentů.');
  if(new Set(pairs.map(p=>p.to)).size!==pairs.length)throw Error('Každý pár musí mít jiný cílový segment.');
  const bounds=[0,1].map(end=>[0,1,2].map(k=>Math[end?'max':'min'](...[target,...sources].map(m=>m.preview_bounds[end][k])))),parts=[];
  for(const q of [1,2,3,4]){const i=pairs.findIndex(p=>p.to===q);parts.push(...(i<0?cut(target,q,0):cut(sources[i],pairs[i].from,i+1,q)));}
  return {...target,parts,preview_bounds:bounds,segment_pairs:pairs.map(p=>({...p})),segment_full_height:true};
}
function bindTextures(model,images){
  const unique=[...new Set(images)];if(unique.length===1)return {...model,texture:unique[0]};
  const width=Math.max(...unique.map(i=>i.width)),height=unique.reduce((n,i)=>n+i.height,0),canvas=document.createElement('canvas');canvas.width=width;canvas.height=height;
  const ctx=canvas.getContext('2d'),tops=new Map();let top=0;for(const image of unique){tops.set(image,top);ctx.drawImage(image,0,top);top+=image.height;}
  for(const p of model.parts){const image=images[p.texture_slot],offset=tops.get(image);p.uv0=p.uv0.map(([u,v])=>[u*image.width/width,(offset+v*image.height)/height]);}
  return {...model,texture:canvas};
}
export function composeTextured(target,source,segment){return bindTextures(composeSegments(target,source,segment),[target.texture,source.texture]);}
export function choiceKey(object,state){return 'openttd-segments-v1:'+object+':'+state;}
export function readChoice(object,state,storage=typeof window==='undefined'?null:window.localStorage){return storage?JSON.parse(storage.getItem(choiceKey(object,state))||'null'):null;}
export async function applyChoice(model,choice,state,readJSON,readTexture){
  if(!choice||choice.mode==='original')return model;
  if(choice.mode==='pairs'||choice.mode==='facades'){
    const pairs=choice.pairs.map(p=>({...p,from:Number(p.from),to:Number(p.to)}));
    const sources=await Promise.all(pairs.map(async p=>{if(!['house-0','house-1'].includes(p.source))throw Error('Neznámý zdrojový dům.');const base='/proposal-data/'+p.source+'/',manifest=await readJSON(base+'manifest.json'),m=await readJSON(base+manifest.native[state].file);return {...m,texture:await readTexture(base+m.texture_file)};}));
    return bindTextures(choice.mode==='facades'?composeFacades(model,choice.target,sources,pairs):composePairs(model,sources,pairs),[model.texture,...sources.map(m=>m.texture)]);
  }
  if(!['house-0','house-1'].includes(choice.source))throw Error('Neznámý zdrojový dům.');
  const base='/proposal-data/'+choice.source+'/',manifest=await readJSON(base+'manifest.json'),source=await readJSON(base+manifest.native[state].file);
  const composed=composeTextured(model,{...source,texture:await readTexture(base+source.texture_file)},Number(choice.segment));
  composed.segment_choice.source_object=choice.source;return composed;
}
