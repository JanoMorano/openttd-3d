// GPL-2.0-only. One tile taken out of a model that covers several tiles.
// Solids that touch and together fit one tile (a hall with its windows, legs and
// chimney) stay whole and go to the tile under their middle; relief and anything
// larger is cut at the tile border. What leans out over the edge of the whole
// site stays with the tile at that edge, so the cuts always add up to the scene.
import {assembleAirportLayout} from './airport-layout-export.mjs';
import {modelBounds} from './assembly-model.js';

const RELIEF=/^(\d+-)?(terrain|grass|rock|dirt|water|sand|blue-ground|sugar$)/;

function solids(part){
  const parent=part.positions.map((_,i)=>i),find=i=>parent[i]===i?i:parent[i]=find(parent[i]),seen=new Map();
  part.positions.forEach((p,i)=>{const key=p.map(v=>v.toFixed(5)).join();if(seen.has(key))parent[find(i)]=find(seen.get(key));else seen.set(key,i);});
  const groups=new Map();
  for(let i=0;i<part.indices.length;i+=3){
    const t=part.indices.slice(i,i+3);parent[find(t[1])]=find(t[0]);parent[find(t[2])]=find(t[0]);
  }
  for(let i=0;i<part.indices.length;i+=3){const root=find(part.indices[i]);if(!groups.has(root))groups.set(root,[]);groups.get(root).push(part.indices.slice(i,i+3));}
  return [...groups.values()];
}

/** Every solid of a scene with the tile that owns it, or null when it is cut. */
const owners=new WeakMap();
function assign(model,together,own){
  if(owners.has(model))return owners.get(model);
  const list=[];
  for(const part of model.parts)for(const triangles of solids(part)){
    const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
    for(const i of triangles.flat())part.positions[i].forEach((v,k)=>{lo[k]=Math.min(lo[k],v);hi[k]=Math.max(hi[k],v);});
    list.push({part,triangles,lo,hi,relief:RELIEF.test(part.name),
      tile:own.find(([name])=>new RegExp(name).test(part.name.replace(/^\d+-/,'')))?.[1]??null});
  }
  // The relief spans the site; without relief everything does.
  const base=list.some(s=>s.relief)?list.filter(s=>s.relief):list,site=[0,2].map(k=>[Math.floor(Math.min(...base.map(s=>s.lo[k]))+1e-6),Math.ceil(Math.max(...base.map(s=>s.hi[k]))-1e-6)]);
  const size=s=>Math.max(s.hi[0]-s.lo[0],s.hi[2]-s.lo[2]),bulk=s=>(s.hi[0]-s.lo[0])*(s.hi[1]-s.lo[1]+.01)*(s.hi[2]-s.lo[2]);
  const free=list.filter(s=>!s.relief&&!s.tile&&size(s)<=1).sort((a,b)=>bulk(b)-bulk(a)),gap=.02;
  while(free.length){
    const first=free.shift(),group=[first],box={lo:[...first.lo],hi:[...first.hi]};
    for(let grown=together;grown;){
      grown=false;
      for(let i=0;i<free.length;i++){
        const s=free[i];
        if(!group.some(g=>[0,1,2].every(k=>s.lo[k]<g.hi[k]+gap&&s.hi[k]>g.lo[k]-gap)))continue;
        const lo=box.lo.map((v,k)=>Math.min(v,s.lo[k])),hi=box.hi.map((v,k)=>Math.max(v,s.hi[k]));
        if(hi[0]-lo[0]>1.25||hi[2]-lo[2]>1.25)continue;
        Object.assign(box,{lo,hi});group.push(...free.splice(i--,1));grown=true;
      }
    }
    const tile=[0,2].map((k,i)=>Math.max(site[i][0],Math.min(site[i][1]-1,Math.floor((box.lo[k]+box.hi[k])/2))));
    for(const s of group)s.tile=tile;
  }
  const result={list,site};
  owners.set(model,result);
  return result;
}

/** Sutherland-Hodgman against the borders of tile column x, row z; the site's own edge does not cut. */
function clip(polygon,x,z,[[x0,x1],[z0,z1]]){
  for(const [axis,edge,sign,open] of [[0,x,1,x===x0],[0,x+1,-1,x+1===x1],[2,z,1,z===z0],[2,z+1,-1,z+1===z1]]){
    if(open)continue;
    const side=v=>sign*(v.position[axis]-edge),out=[];
    polygon.forEach((a,i)=>{
      const b=polygon[(i+1)%polygon.length],da=side(a),db=side(b);
      if(da>=0)out.push(a);
      if(da*db<0){const t=da/(da-db),mix=(p,q)=>p.map((v,k)=>v+(q[k]-v)*t);
        out.push({position:mix(a.position,b.position),normal:mix(a.normal,b.normal),uv:mix(a.uv,b.uv),pixel:t<.5?a.pixel:b.pixel,colour:a.colour&&mix(a.colour,b.colour)});}
    });
    polygon=out;
  }
  return polygon;
}

/**
 * Tile (x,z) in tile units of a built scene {model,atlas}, moved to the origin.
 * `together:false` places every solid by its own middle: for one crowded
 * structure like the oil rig, where everything touches everything.
 * `own` lists [name pattern,[x,z]] for parts the game draws with a given tile.
 */
export function cutTile({model,atlas},x,z,textureFile,{together=true,own=[]}={}){
  const {list,site}=assign(model,together,own),parts=new Map();
  for(const {part,triangles,tile} of list){
    if(tile&&(tile[0]!==x||tile[1]!==z))continue;
    for(const triangle of triangles){
      const polygon=triangle.map(i=>({position:part.positions[i],normal:part.normals[i],uv:part.uv0[i],pixel:part.source_pixels[i],colour:part.colours?.[i]}));
      const kept=tile?polygon:clip(polygon,x,z,site);
      if(kept.length<3)continue;
      if(!parts.has(part))parts.set(part,{...part,positions:[],normals:[],uv0:[],indices:[],source_pixels:[],...(part.colours?{colours:[]}:{})});
      const out=parts.get(part),at=out.positions.length;
      for(const v of kept){out.positions.push([v.position[0]-x,v.position[1],v.position[2]-z]);out.normals.push(v.normal);out.uv0.push(v.uv);out.source_pixels.push(v.pixel);out.colours?.push(v.colour);}
      for(let i=1;i+1<kept.length;i++)out.indices.push(at,at+i,at+i+1);
    }
  }
  const cut={model:{...model,parts:[...parts.values()]},atlas};
  const result=assembleAirportLayout([[0,0,0]],()=>cut,textureFile);
  result.model.preview_bounds=modelBounds(result.model);
  return result;
}
