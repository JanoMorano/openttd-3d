// GPL-2.0-only. Shape files for industry tiles: a few parametric parts in
// catalog trace units (tile = 16, y in screen pixels), expanded to faces.
// Part types:
//   box   lo,hi            gable lo,hi,axis x|z,ridge,count   lean lo,hi,side,ridge
//   hip   lo,hi,ridge,inset [dx,dz] (top rectangle shrunk by inset; 0 height sides vertical)
//   cyl   a,b,r,r2,n       bar a,b,w                          sphere c,r,sy (vertical scale)
//   mesh  faces [[x,y,z],...] counter-clockwise from outside
//   terrain step,heights[z][x],cells[z] (one letter per cell),kinds {letter:{name,rear,fill}}: open relief surface
// Options: id; on:"<id>" puts a part on top of another one (x/z from it, grown
// by `over`; height by `rise`); lock:true or [fields] keeps values in the fit;
// free:true lets a part leave the tile; rear:[x,y] = top-left of an opaque 4×4
// sprite patch that paints the part's faces the drawing never shows;
// fill:[x,y] = the same kind of patch for areas of visible faces that another
// part hides in the drawing (e.g. the yard behind a building).
const sub=(a,b)=>a.map((v,k)=>v-b[k]),cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2],norm=a=>{const l=Math.hypot(...a)||1;return a.map(v=>v/l);};

const top=p=>p.type==='mesh'?Math.max(...p.faces.flat().map(v=>v[1])):p.type==='sphere'?p.c[1]+p.r*(p.sy??1):Math.max(...[p.ridge,p.hi?.[1],p.a?.[1],p.b?.[1]].filter(v=>v!==undefined));
/** Terrain becomes one part per kind of surface, so each has its own patches. */
const split=shape=>shape.parts.flatMap(p=>p.type!=='terrain'||!p.kinds?[p]:Object.entries(p.kinds).filter(([k])=>p.cells.some(row=>row.includes(k)))
  .map(([letter,kind])=>({...p,...kind,kinds:undefined,letter})));
/** Fill in x/z and heights of parts that stand on another part. */
export function resolve(shape){
  const byId=new Map(),out=[];
  for(const raw of split(shape)){
    let p=structuredClone(raw);
    if(p.on!==undefined&&!p.resolved){
      const q=byId.get(p.on);if(!q)throw Error(`"on" refers to an unknown or later part: ${p.on}`);
      const y=q.hi?q.hi[1]:top(q);
      if(p.type==='cyl'||p.type==='bar'){p.a=[p.a[0],y,p.a[2]];p.b=[p.b[0],y+p.rise,p.b[2]];}
      else{
        const o=p.over??0,lo=q.lo??[q.a[0]-q.r,0,q.a[2]-q.r],hi=q.hi??[q.a[0]+q.r,0,q.a[2]+q.r];
        p.lo=[lo[0]-o,y,lo[2]-o];p.hi=[hi[0]+o,y,hi[2]+o];
        if(p.type==='box')p.hi[1]=y+p.rise;else p.ridge=y+p.rise;
      }
    }
    if(p.on!==undefined)p.resolved=true;
    if(p.id!==undefined)byId.set(p.id,p);
    out.push(p);
  }
  return out;
}

function solid(p){
  const boxFaces=(l,h)=>{const [a,b,c]=l,[d,e,f]=h;return [
    [[a,b,c],[a,b,f],[a,e,f],[a,e,c]],[[d,b,c],[d,e,c],[d,e,f],[d,b,f]],[[a,b,c],[d,b,c],[d,b,f],[a,b,f]],
    [[a,e,c],[a,e,f],[d,e,f],[d,e,c]],[[a,b,c],[a,e,c],[d,e,c],[d,b,c]],[[a,b,f],[d,b,f],[d,e,f],[a,e,f]]];};
  const ringFrame=(a,b)=>{const d=norm(sub(b,a)),r=norm(cross(d,Math.abs(d[1])<.9?[0,1,0]:[1,0,0]));return [r,cross(r,d)];};
  const at=(c,r,u,x,y)=>c.map((v,k)=>v+r[k]*x+u[k]*y);
  if(p.type==='terrain'){
    const {step,heights:H}=p,F=[],V=(i,j)=>[i*step,H[j][i],j*step];
    for(let j=0;j<H.length-1;j++)for(let i=0;i<H[0].length-1;i++){
      if(p.letter&&p.cells[j][i]!==p.letter)continue;
      const a=V(i,j),b=V(i+1,j),c=V(i+1,j+1),d=V(i,j+1);
      if(Math.abs(a[1]+c[1]-b[1]-d[1])<1e-6)F.push([a,d,c,b]);
      // Fold along the flatter diagonal.
      else if(Math.abs(a[1]-c[1])<=Math.abs(b[1]-d[1]))F.push([a,d,c],[a,c,b]);else F.push([a,d,b],[d,c,b]);
    }
    return F.map(f=>newell(f)[1]<0?[...f].reverse():f);
  }
  if(p.type==='mesh')return p.faces; // ready faces, outward
  const pieces=[];
  if(p.type==='box')pieces.push(boxFaces(p.lo,p.hi));
  else if(p.type==='gable'){
    const [x0,y0,z0]=p.lo,[x1,y1,z1]=p.hi,n=p.count??1,alongX=(p.axis??'x')==='x';
    for(let i=0;i<n;i++){
      const s=alongX?[z0+(z1-z0)*i/n,z0+(z1-z0)*(i+1)/n]:[x0+(x1-x0)*i/n,x0+(x1-x0)*(i+1)/n],m=(s[0]+s[1])/2,e=alongX?[x0,x1]:[z0,z1];
      const P=(t,y,w)=>alongX?[t,y,w]:[w,y,t];
      const A=P(e[0],y1,s[0]),B=P(e[1],y1,s[0]),C=P(e[1],y1,s[1]),D=P(e[0],y1,s[1]),R=P(e[0],p.ridge,m),Q=P(e[1],p.ridge,m);
      pieces.push([[A,B,C,D],[A,B,Q,R],[D,C,Q,R],[A,R,D],[B,Q,C]]);
    }
    if(y1>y0)pieces.push(boxFaces(p.lo,p.hi));
  }else if(p.type==='lean'||p.type==='hip'){
    const [x0,y0,z0]=p.lo,[x1,y1,z1]=p.hi,r=p.ridge,B=[[x0,z0],[x1,z0],[x1,z1],[x0,z1]];
    let T;
    if(p.type==='lean'){const h={x0:[r,y1,y1,r],x1:[y1,r,r,y1],z0:[r,r,y1,y1],z1:[y1,y1,r,r]}[p.side??'z0'];T=B.map(([x,z],i)=>[x,h[i],z]);}
    else{const [ix,iz]=p.inset??[(x1-x0)/2,(z1-z0)/2],dx=Math.min(ix,(x1-x0)/2),dz=Math.min(iz,(z1-z0)/2);
      T=[[x0+dx,r,z0+dz],[x1-dx,r,z0+dz],[x1-dx,r,z1-dz],[x0+dx,r,z1-dz]];}
    const L=B.map(([x,z])=>[x,y1,z]);
    pieces.push([L,T,...[0,1,2,3].map(i=>[L[i],L[(i+1)%4],T[(i+1)%4],T[i]])]);
    if(y1>y0)pieces.push(boxFaces(p.lo,p.hi));
  }else if(p.type==='cyl'){
    const n=p.n??12,[r,u]=ringFrame(p.a,p.b),ring=(c,q)=>Array.from({length:n},(_,i)=>at(c,r,u,Math.cos(2*Math.PI*i/n)*q,Math.sin(2*Math.PI*i/n)*q));
    const A=ring(p.a,p.r),B=ring(p.b,Math.max(p.r2??p.r,.001));
    pieces.push([A,B,...A.map((v,i)=>[v,A[(i+1)%n],B[(i+1)%n],B[i]])]);
  }else if(p.type==='bar'){
    const [r,u]=ringFrame(p.a,p.b),ring=c=>[[-1,-1],[1,-1],[1,1],[-1,1]].map(([x,y])=>at(c,r,u,x*p.w,y*p.w)),A=ring(p.a),B=ring(p.b);
    pieces.push([A,B,...A.map((v,i)=>[v,A[(i+1)%4],B[(i+1)%4],B[i]])]);
  }else if(p.type==='sphere'){
    const n=p.n??12,m=6,sy=p.sy??1,V=(j,i)=>{const f=Math.PI*j/m-Math.PI/2,t=2*Math.PI*i/n;return [p.c[0]+p.r*Math.cos(f)*Math.cos(t),p.c[1]+p.r*sy*Math.sin(f),p.c[2]+p.r*Math.cos(f)*Math.sin(t)];},F=[];
    for(let j=0;j<m;j++)for(let i=0;i<n;i++)F.push(j===0?[V(0,0),V(1,i),V(1,i+1)]:j===m-1?[V(j,i),V(j,i+1),V(m,0)]:[V(j,i),V(j,i+1),V(j+1,i+1),V(j+1,i)]);
    pieces.push(F);
  }else throw Error('Unknown part type '+p.type);
  // Every piece is convex, so outward means away from its centre.
  return pieces.flatMap(F=>{
    const all=F.flat(),c=[0,1,2].map(k=>all.reduce((s,v)=>s+v[k],0)/all.length);
    return F.map(clean).filter(f=>f.length>2).map(f=>{const n=newell(f),m=[0,1,2].map(k=>f.reduce((s,v)=>s+v[k],0)/f.length);return dot(n,sub(m,c))<0?[...f].reverse():f;})
      .filter(f=>Math.hypot(...newell(f))>1e-6);
  });
}
const clean=f=>f.filter((v,i)=>Math.hypot(...sub(v,f[(i+f.length-1)%f.length]))>1e-4);
export const newell=f=>f.reduce((n,v,i)=>{const w=f[(i+1)%f.length];return [n[0]+(v[1]-w[1])*(v[2]+w[2]),n[1]+(v[2]-w[2])*(v[0]+w[0]),n[2]+(v[0]-w[0])*(v[1]+w[1])];},[0,0,0]);

/** Named parts with outward faces: [{name,faces,src}] in file order. */
export const expand=shape=>resolve(shape).map((p,i)=>({name:p.name,faces:solid(p),src:i}));
/** The same as "mesh" parts for build_primitives.py. */
export const expanded=shape=>({parts:expand(shape).map(({name,faces})=>({name,type:'mesh',faces}))});
/** Recipe options for the rear patches, keyed by part name. */
/** The 16 pixels of a patch [x,y] or, for thin things, [x,y,width,height] repeated. */
export const patchPixels=([x,y,w=4,h=4])=>Array.from({length:16},(_,i)=>[x+i%4%w,y+(i>>2)%h]);
export const rearSwatches=(shape,rename=n=>n)=>Object.fromEntries(split(shape).filter(p=>p.rear).map(p=>[rename(p.name),
  {pixels:patchPixels(p.rear)}]));
/** Recipe option for the hidden areas of visible faces, keyed by face. */
export function hiddenFill(shape){
  const patch=new Map(split(shape).filter(p=>p.fill).map(p=>[p.name,p.fill])),count=new Map(),out={};
  for(const {name,faces} of expand(shape))count.set(name,(count.get(name)??0)+faces.length);
  for(const [name,at] of patch)for(let i=0;i<count.get(name);i++)out[`${name}-f${i}`]=patchPixels(at);
  return out;
}
