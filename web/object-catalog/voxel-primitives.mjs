// GPL-2.0-only. Shape vocabulary for authored object recipes.
//
// Everything here works in OpenTTD world units: one tile is TILE_SIZE across in
// x and y, z grows upward, and the tile's north corner is the origin. A recipe is
// a list of calls, each `[name, ...numbers]`, so a whole building fits on one line.
// No geometry is derived from artwork; recipes are authored and the sprite is
// projection-mapped onto them afterwards.
import assert from 'node:assert/strict';
export const TILE_SIZE=16;

/**
 * The direction the original sprite was drawn from, in world units. A face whose
 * normal points away from it was never drawn, so it must not sample the pixels
 * that merely happen to project onto it.
 */
const SOURCE_VIEW=[1,1,2];
export const seenBySource=([nx,ny,nz])=>nx*SOURCE_VIEW[0]+ny*SOURCE_VIEW[1]+nz*SOURCE_VIEW[2]>1e-9;

/** Collects faces and turns them into an indexed triangle mesh with flat normals. */
class Builder {
  constructor(){this.positions=[];this.normals=[];this.indices=[];this.hidden=[];this.rows=[];this.row=0;}
  /** One planar convex face, vertices in order; the winding gives the normal. */
  face(vertices){
    assert(vertices.length>=3,'A face needs three corners');
    const [a,b,c]=vertices,u=[b[0]-a[0],b[1]-a[1],b[2]-a[2]],v=[c[0]-a[0],c[1]-a[1],c[2]-a[2]];
    const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
    const length=Math.hypot(...n);if(length<1e-9)return; // Degenerate: nothing to draw.
    const unit=n.map(k=>k/length),base=this.positions.length,away=!seenBySource(unit);
    for(const p of vertices){this.positions.push(p);this.normals.push(unit);this.hidden.push(away);this.rows.push(this.row);}
    for(let i=1;i+1<vertices.length;i++)this.indices.push(base,base+i,base+i+1);
  }
}

/** Signed area of a footprint, so recipes may list corners either way round. */
const area=poly=>poly.reduce((sum,p,i)=>{const q=poly[(i+1)%poly.length];return sum+(p[0]*q[1]-q[0]*p[1]);},0)/2;

/** Walls, floor and ceiling over an arbitrary footprint. */
function extrude(build,poly,z0,z1){
  const ring=area(poly)<0?[...poly].reverse():poly;
  build.face(ring.map(([x,y])=>[x,y,z1]));
  build.face([...ring].reverse().map(([x,y])=>[x,y,z0]));
  for(let i=0;i<ring.length;i++){
    const a=ring[i],b=ring[(i+1)%ring.length];
    build.face([[a[0],a[1],z0],[b[0],b[1],z0],[b[0],b[1],z1],[a[0],a[1],z1]]);
  }
}

/** Corners of an ellipse, used by the round shapes. */
const ellipse=(cx,cy,rx,ry,sides)=>Array.from({length:sides},(_,i)=>{
  const t=i/sides*Math.PI*2;return [cx+Math.cos(t)*rx,cy+Math.sin(t)*ry];
});

export const PRIMITIVES={
  /** Axis-aligned block: the workhorse. */
  box(build,x,y,z,sx,sy,sz){extrude(build,[[x,y],[x+sx,y],[x+sx,y+sy],[x,y+sy]],z,z+sz);},

  /** Any footprint, extruded. Corners are absolute, so L and Z plans are one call. */
  prism(build,z,sz,poly){assert(Array.isArray(poly)&&poly.length>=3,'prism needs a footprint');extrude(build,poly,z,z+sz);},

  /** Two-sided pitched roof; the ridge runs along the longer side. */
  gable(build,x,y,z,sx,sy,sz){
    const alongX=sx>=sy,top=z+sz;
    const c=[[x,y,z],[x+sx,y,z],[x+sx,y+sy,z],[x,y+sy,z]];
    const ridge=alongX
      ?[[x,y+sy/2,top],[x+sx,y+sy/2,top]]
      :[[x+sx/2,y,top],[x+sx/2,y+sy,top]];
    build.face([c[3],c[2],c[1],c[0]]);
    if(alongX){
      build.face([c[0],c[1],ridge[1],ridge[0]]);
      build.face([c[2],c[3],ridge[0],ridge[1]]);
      build.face([c[1],c[2],ridge[1]]);
      build.face([c[3],c[0],ridge[0]]);
    }else{
      build.face([c[1],c[2],ridge[1],ridge[0]]);
      build.face([c[3],c[0],ridge[0],ridge[1]]);
      build.face([c[0],c[1],ridge[0]]);
      build.face([c[2],c[3],ridge[1]]);
    }
  },

  /** Four-sided pitched roof; `inset` shrinks the ridge, zero gives a pyramid. */
  hip(build,x,y,z,sx,sy,sz,inset=0){
    const top=z+sz,i=Math.min(inset,sx/2,sy/2);
    const b=[[x,y,z],[x+sx,y,z],[x+sx,y+sy,z],[x,y+sy,z]];
    const t=[[x+i,y+i,top],[x+sx-i,y+i,top],[x+sx-i,y+sy-i,top],[x+i,y+sy-i,top]];
    build.face([b[3],b[2],b[1],b[0]]);
    build.face(t);
    for(let k=0;k<4;k++)build.face([b[k],b[(k+1)%4],t[(k+1)%4],t[k]]);
  },

  /** Single slope. `dir` 0..3 picks which edge stays low: +x, +y, -x, -y. */
  wedge(build,x,y,z,sx,sy,sz,dir=0){
    const top=z+sz,b=[[x,y],[x+sx,y],[x+sx,y+sy],[x,y+sy]];
    // A corner is high unless it touches the low edge.
    const lowEdge=[[0,1],[1,2],[2,3],[3,0]][dir%4];
    const hz=b.map((_,k)=>lowEdge.includes(k)?z:top);
    build.face([[...b[3],z],[...b[2],z],[...b[1],z],[...b[0],z]]);
    build.face(b.map((p,k)=>[...p,hz[k]]));
    for(let k=0;k<4;k++){
      const a=b[k],c=b[(k+1)%4];
      build.face([[...a,z],[...c,z],[...c,hz[(k+1)%4]],[...a,hz[k]]]);
    }
  },

  /** Elliptical column; `sides` keeps the voxel look honest at low counts. */
  round(build,x,y,z,rx,ry,sz,sides=8){extrude(build,ellipse(x+rx,y+ry,rx,ry,Math.max(3,sides)),z,z+sz);},

  /** Elliptical cone or spire. */
  cone(build,x,y,z,rx,ry,sz,sides=8){
    const ring=ellipse(x+rx,y+ry,rx,ry,Math.max(3,sides)),apex=[x+rx,y+ry,z+sz];
    build.face([...ring].reverse().map(([a,b])=>[a,b,z]));
    for(let i=0;i<ring.length;i++){
      const a=ring[i],b=ring[(i+1)%ring.length];
      build.face([[a[0],a[1],z],[b[0],b[1],z],apex]);
    }
  },

  /** Tapered column: a trunk is never the same width at the top as at the foot. */
  trunk(build,x,y,z,r,h,sides=6){
    const n=Math.max(3,sides),steps=3;
    for(let k=0;k<steps;k++){
      const lo=r*(1-k/steps*0.4),hi=r*(1-(k+1)/steps*0.4);
      const z0=z+h*k/steps,z1=z+h*(k+1)/steps;
      const a=ellipse(x+r,y+r,lo,lo,n),b=ellipse(x+r,y+r,hi,hi,n);
      if(!k)build.face([...a].reverse().map(([u,v])=>[u,v,z0]));
      for(let i=0;i<n;i++){const j=(i+1)%n;
        build.face([[a[i][0],a[i][1],z0],[a[j][0],a[j][1],z0],[b[j][0],b[j][1],z1],[b[i][0],b[i][1],z1]]);}
      if(k===steps-1)build.face(b.map(([u,v])=>[u,v,z1]));
    }
  },

  /**
   * A crown: rings that swell to the middle and close at the top. `fullness`
   * moves it between a conifer's cone and a broadleaf's dome, which is the one
   * difference that matters between the tree families.
   */
  foliage(build,x,y,z,rx,ry,h,layers=4,fullness=1){
    const m=Math.max(2,layers),n=6;
    const profile=k=>{
      const t=k/m;
      return Math.max(0.06,Math.pow(Math.sin(Math.PI*Math.min(1,t*0.5+0.5)),1/Math.max(0.25,fullness))*(1-t*(1-fullness*0.45)));
    };
    for(let k=0;k<m;k++){
      const lo=profile(k),hi=profile(k+1),z0=z+h*k/m,z1=z+h*(k+1)/m;
      const a=ellipse(x+rx,y+ry,rx*lo,ry*lo,n),b=ellipse(x+rx,y+ry,rx*hi,ry*hi,n);
      if(!k)build.face([...a].reverse().map(([u,v])=>[u,v,z0]));
      for(let i=0;i<n;i++){const j=(i+1)%n;
        build.face([[a[i][0],a[i][1],z0],[a[j][0],a[j][1],z0],[b[j][0],b[j][1],z1],[b[i][0],b[i][1],z1]]);}
      if(k===m-1)build.face(b.map(([u,v])=>[u,v,z1]));
    }
  },

  /** Half-ellipsoid, stacked as rings so it stays cheap. */
  dome(build,x,y,z,rx,ry,sz,sides=8,rings=4){
    const n=Math.max(3,sides),m=Math.max(1,rings);
    const at=k=>{const a=k/m*Math.PI/2;return {r:Math.cos(a),h:Math.sin(a)*sz};};
    build.face([...ellipse(x+rx,y+ry,rx,ry,n)].reverse().map(([a,b])=>[a,b,z]));
    for(let k=0;k<m;k++){
      const lo=at(k),hi=at(k+1);
      const a=ellipse(x+rx,y+ry,rx*lo.r,ry*lo.r,n),b=ellipse(x+rx,y+ry,rx*hi.r,ry*hi.r,n);
      for(let i=0;i<n;i++){
        const j=(i+1)%n;
        build.face([[a[i][0],a[i][1],z+lo.h],[a[j][0],a[j][1],z+lo.h],[b[j][0],b[j][1],z+hi.h],[b[i][0],b[i][1],z+hi.h]]);
      }
    }
  },
};

/**
 * Run one recipe and return an indexed mesh in world units.
 *
 * Alongside the geometry each vertex carries a **sample position**: where the
 * original sprite should be read for it. A face the sprite never saw samples a
 * face it did, mirrored across the tile's anti-diagonal — `(x,y) -> (c-y, c-x)`.
 *
 * That mirror, and not a half turn, is what makes an orbit read correctly. The
 * two drawn walls differ: one brick, one grey. Walking round to the back, the
 * viewer must see them swap sides. A half turn maps the rear-left wall onto the
 * front-left one, so the back looks identical to the front and the building
 * stops turning. The anti-diagonal maps rear-left onto front-RIGHT, so brick and
 * grey change places exactly as they would on a real building. Nothing is invented.
 *
 * @param parts Recipe rows, each `[primitive, ...arguments]`.
 */
export function buildRecipe(parts){
  const build=new Builder();
  for(const [index,row] of parts.entries()){
    assert(Array.isArray(row)&&row.length,`Recipe row ${index} is empty`);
    const [name,...args]=row,primitive=PRIMITIVES[name];
    assert(primitive,`Unknown primitive '${name}' in row ${index}; known: ${Object.keys(PRIMITIVES).join(', ')}`);
    build.row=index; // Every face remembers the recipe row it came from.
    primitive(build,...args);
  }
  assert(build.positions.length,'Recipe produced no geometry');
  const axis=[0,1].map(k=>{
    const values=build.positions.map(p=>p[k]);
    return (Math.min(...values)+Math.max(...values))/2;
  });
  const fold=axis[0]+axis[1];
  const sample=build.positions.map((p,i)=>build.hidden[i]?[fold-p[1],fold-p[0],p[2]]:p);
  return {positions:build.positions,normals:build.normals,indices:build.indices,sample,
    hidden:build.hidden,rows:build.rows,axis};
}
