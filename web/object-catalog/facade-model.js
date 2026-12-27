// Catalog wall skins. UV always comes from the loaded, provenance-bearing atlas.
import {buildHouse0Stages} from './house-0-geometry.js';
import {buildHouse1Stages} from './house-1-geometry.mjs';
const layouts=new Map(),fields=['positions','normals','uv0','colours'];
export const facadeNames=['1–2 · přední levá','2–3 · přední pravá','3–4 · zadní levá','4–1 · zadní pravá'];
export function facadeLayout(model,id){
  if(!layouts.has(id)){
    // Geometry/ownership only. Placeholder samples never enter the rendered mesh/UV.
    const stages=id==='house-0'?buildHouse0Stages(()=>[64,64,64,255]):buildHouse1Stages(Object.fromEntries(['foundation','slab','slab-finished','construction-brick','brick','construction-glass','glass','frame','cream','roof','foundation-frame'].map(k=>[k,{source_sprite:1428,source_rect:[0,0,1,1]}])));
    layouts.set(id,stages);
  }
  const points=model.parts[0].positions,reference=layouts.get(id).find(stage=>points.length===stage.parts[0].positions.length&&points.every((p,i)=>p.every((v,k)=>v===stage.parts[0].positions[i][k])));
  if(!reference)throw Error('Fasády neodpovídají geometrii autorského modelu.');
  return reference.facades.map(w=>({...w,bounds:[0,1].map(end=>[0,1,2].map(k=>Math[end?'max':'min'](...points.slice(w.box*24,w.box*24+24).map(p=>p[k]))))}));
}
const empty=()=>Object.fromEntries(fields.map(k=>[k,[]]).concat([['indices',[]]]));
function append(out,p,box){const offset=out.positions.length;for(const k of fields)out[k].push(...p[k].slice(box*24,box*24+24).map(v=>[...v]));out.indices.push(...p.indices.slice(box*36,box*36+36).map(i=>i-box*24+offset));}
const vector=(p,side)=>side===1?[p[0],p[1],p[2]]:side===2?[-p[2],p[1],p[0]]:side===3?[-p[0],p[1],-p[2]]:[p[2],p[1],-p[0]];
const world=(p,side)=>side===1?p:side===2?[p[2],p[1],-p[0]]:side===3?[-p[0],p[1],-p[2]]:[-p[2],p[1],p[0]];
function frame(walls,side){const points=walls.flatMap(w=>w.bounds.map(p=>vector(p,side)));return [0,1].map(end=>[0,1,2].map(k=>Math[end?'max':'min'](...points.map(p=>p[k]))));}
function profiles(walls,side){return [...new Set(walls.map(w=>w.group))].map(group=>frame(walls.filter(w=>w.group===group),side));}
function verticalProfile(frames,bounds){const shared=frames.filter(f=>Math.min(f[1][0],bounds[1][0])-Math.max(f[0][0],bounds[0][0])>1e-9);return [Math.min(...shared.map(f=>f[0][1])),Math.max(...shared.map(f=>f[1][1]))];}
export function composeFacades(target,targetId,sources,pairs){
  if(!pairs.length||pairs.length>2||pairs.some(p=>![1,2,3,4].includes(p.from)||![1,2,3,4].includes(p.to)))throw Error('Vyber jeden nebo dva platné páry fasád.');
  if(new Set(pairs.map(p=>p.to)).size!==pairs.length)throw Error('Každý pár musí mít jinou cílovou fasádu.');
  const layout=facadeLayout(target,targetId),removed=new Set(layout.filter(w=>pairs.some(p=>p.to===w.side)).map(w=>w.box)),kept=empty();
  for(let b=0;b<target.parts[0].positions.length/24;b++)if(!removed.has(b))append(kept,target.parts[0],b);
  const parts=[{...kept,texture_slot:0},...target.parts.slice(1).map(p=>({...structuredClone(p),texture_slot:0}))],guides=[];
  for(const [index,pair] of pairs.entries()){
    const source=sources[index],walls=facadeLayout(source,pair.source).filter(w=>w.side===pair.from),dest=layout.filter(w=>w.side===pair.to),sf=frame(walls,pair.from),tf=frame(dest,pair.to),sp=profiles(walls,pair.from),tp=profiles(dest,pair.to),out={...empty(),texture_slot:index+1,facade:pair.to};
    for(const group of new Set(dest.map(w=>w.group))){
      const bounds=frame(dest.filter(w=>w.group===group),pair.to),dy=verticalProfile(tp,bounds),u0=(bounds[0][0]-tf[0][0])/(tf[1][0]-tf[0][0]),u1=(bounds[1][0]-tf[0][0])/(tf[1][0]-tf[0][0]);
      guides.push([[bounds[0][0],bounds[0][1],bounds[1][2]],[bounds[1][0],bounds[0][1],bounds[1][2]],[bounds[1][0],bounds[1][1],bounds[1][2]],[bounds[0][0],bounds[1][1],bounds[1][2]]].map(p=>world(p,pair.to)));
      for(const wall of walls){
        const sourceBounds=frame(walls.filter(w=>w.group===wall.group),pair.from),sy=verticalProfile(sp,sourceBounds),p=source.parts[0],box=wall.box,points=p.positions.slice(box*24,box*24+24),us=points.map(v=>(vector(v,pair.from)[0]-sf[0][0])/(sf[1][0]-sf[0][0]));
        const low=Math.max(u0,Math.min(...us)),high=Math.min(u1,Math.max(...us));if(high-low<1e-9)continue;
        const y0=Math.max(wall.bounds[0][1],sy[0]+(bounds[0][1]-dy[0])/(dy[1]-dy[0])*(sy[1]-sy[0])),y1=Math.min(wall.bounds[1][1],sy[0]+(bounds[1][1]-dy[0])/(dy[1]-dy[0])*(sy[1]-sy[0]));if(y1-y0<1e-9)continue;
        for(let f=0;f<6;f++){
          const at=box*24+f*4,a=p.positions[at],u=p.positions[at+1].map((x,k)=>x-a[k]),v=p.positions[at+3].map((x,k)=>x-a[k]),offset=out.positions.length;
          for(let c=0;c<4;c++){
            const local=vector(p.positions[at+c],pair.from),q=Math.max(low,Math.min(high,(local[0]-sf[0][0])/(sf[1][0]-sf[0][0])));
            const clippedY=Math.max(y0,Math.min(y1,local[1])),clipped=world([sf[0][0]+q*(sf[1][0]-sf[0][0]),clippedY,local[2]],pair.from),d=clipped.map((x,k)=>x-a[k]),s=d.reduce((n,x,k)=>n+x*u[k],0)/u.reduce((n,x)=>n+x*x,0),t=d.reduce((n,x,k)=>n+x*v[k],0)/v.reduce((n,x)=>n+x*x,0);
            const interpolate=key=>p[key][at].map((x,k)=>s>=t?x+(s-t)*(p[key][at+1][k]-x)+t*(p[key][at+2][k]-x):x+s*(p[key][at+2][k]-x)+(t-s)*(p[key][at+3][k]-x));
            const y=dy[0]+(clippedY-sy[0])/(sy[1]-sy[0])*(dy[1]-dy[0]);
            out.positions.push(world([tf[0][0]+q*(tf[1][0]-tf[0][0]),y,bounds[1][2]+local[2]-sourceBounds[1][2]],pair.to));out.normals.push(world(vector(p.normals[at+c],pair.from),pair.to));out.uv0.push(interpolate('uv0'));out.colours.push(interpolate('colours'));
          }
          out.indices.push(...[0,1,2,0,2,3].map(i=>offset+i));
        }
      }
    }
    parts.push(out);
  }
  return {...target,parts,facade_pairs:pairs.map(p=>({...p})),facade_full_height:true,facade_guides:guides};
}
