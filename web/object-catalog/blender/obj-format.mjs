// GPL-2.0-only. Wavefront OBJ in catalog trace units: one tile is x,z 0..16,
// y in screen pixels (8 per height level). OBJ is y-up, which is what Blender
// exports with its default "Y up, -Z forward" axes, so no axis swap is needed.

/** Catalog mesh JSON (tile units) to OBJ text, one OBJ object per part. */
export function catalogToOBJ(model,{skip=[]}={}){
  const lines=['# OpenTTD-3D catalog mesh in trace units (tile = 16, height level = 8)'];
  let base=1;
  for(const part of model.parts){
    if(skip.includes(part.name))continue;
    lines.push(`o ${part.name}`);
    for(const [x,y,z] of part.positions)lines.push(`v ${+(x*16).toFixed(5)} ${+(y*32).toFixed(5)} ${+(z*16).toFixed(5)}`);
    for(let i=0;i<part.indices.length;i+=3)
      lines.push(`f ${part.indices.slice(i,i+3).map(v=>v+base).join(' ')}`);
    base+=part.positions.length;
  }
  return lines.join('\n')+'\n';
}

/** OBJ text to catalog "mesh" parts: [{kind:'mesh',name,faces:[[[x,y,z],...],...]}]. */
export function objToParts(text){
  const vertices=[],parts=[];let part=null;
  for(const raw of text.split('\n')){
    const line=raw.trim(),[tag,...rest]=line.split(/\s+/);
    if(tag==='v')vertices.push(rest.slice(0,3).map(Number));
    else if(tag==='o'||tag==='g'){part={kind:'mesh',name:rest.join(' ')||`part-${parts.length}`,faces:[]};parts.push(part);}
    else if(tag==='f'){
      if(!part){part={kind:'mesh',name:'part-0',faces:[]};parts.push(part);}
      const ids=rest.map(token=>{const n=Number(token.split('/')[0]);return n<0?vertices.length+n:n-1;});
      if(ids.length<3||ids.some(n=>!vertices[n]))throw Error(`Bad face: ${line}`);
      // Quads stay quads when planar; anything else becomes a fan of triangles.
      const corners=ids.map(n=>vertices[n]);
      part.faces.push(...split(corners));
    }
  }
  return parts.filter(p=>p.faces.length);
}

/** The faces a catalog mesh can hold: triangles and planar quads. */
export function split(corners){
  if(corners.length===3||corners.length===4&&planar(corners))return [corners];
  return corners.slice(2).map((c,i)=>[corners[0],corners[i+1],c]);
}

function planar([a,b,c,d]){
  const u=b.map((v,k)=>v-a[k]),w=c.map((v,k)=>v-a[k]),t=d.map((v,k)=>v-a[k]);
  const n=[u[1]*w[2]-u[2]*w[1],u[2]*w[0]-u[0]*w[2],u[0]*w[1]-u[1]*w[0]];
  const len=Math.hypot(...n)||1;
  return Math.abs(n[0]*t[0]+n[1]*t[1]+n[2]*t[2])/len<1e-4;
}

// Blender models sit in tile coordinates. The catalog projects the sprite in
// sprite-local coordinates and moves the result by the anchor afterwards, as
// OpenTTD moves a building by its bounding-box origin. An OpenTTD origin
// (dx,dy) is the catalog anchor [dy,dx]: catalog x runs along OpenTTD y.
export const anchorFromOrigin=(dx,dy)=>[dy,dx];
export const anchorScreen=([x,z])=>[2*(x-z),x+z];
export const shiftParts=(parts,[x,z])=>parts.map(p=>({...p,faces:p.faces.map(f=>f.map(([a,b,c])=>[a-x,b,c-z]))}));
export function anchorArg(argv){
  const flag=argv.find(a=>a.startsWith('anchor='));
  return {anchor:flag?flag.slice(7).split(',').map(Number):[0,0],rest:argv.filter(a=>a!==flag)};
}
