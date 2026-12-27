// GPL-2.0-only. Tracing: the drawing is read, not fitted.
//
// A house sprite is a parallel projection of a prismatic solid. Every edge of
// such a solid lies on one of the three world axes or in a roof plane, and the
// projection maps each axis to a fixed screen direction:
//   x  -> (+2, +1) per unit      z -> (-2, +1) per unit      y -> (0, -1) per unit
// So a screen point that is known to lie on a known axis line, or on the ground,
// has exactly one world position. The procedure is descriptive geometry, not a
// search: read the corner pixels, invert the projection, build the solid from
// the numbers, and measure how much of the drawing the solid covers.
//
// The sprite offset places the solid on its tile for free: the tile's north
// corner is screen (0,0), and the sprite's top-left pixel is at that offset.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {project,faceNormal,authentic,skin,mend,mirror,blank,frameOf,render,enlarge,paste,text,turn}
  from './sprite-skin-prototype.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const exportRoot=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
const sprites=new Map(JSON.parse(fs.readFileSync(path.join(exportRoot,'sprites.json'),'utf8')).map(s=>[s.id,s]));
const out=path.join(root,'build/v2/SPRITE-TRACE-20261108');
fs.mkdirSync(out,{recursive:true});

/* ------------------------------------------------------------------- reading */
// Invert the projection for the cases a trace needs. Screen points are sprite
// pixel coordinates (pixel centres, hence the .5), offset is the sprite's own.
export const toScreen=(px,py,offset)=>[px+offset[0],py+offset[1]];
/** A point on the ground (y=0): both x and z follow from the screen point. */
export function onGround(px,py,offset){
  const [sx,sy]=toScreen(px,py,offset);
  return [(sy+sx/2)/2,0,(sy-sx/2)/2];
}
/** A point straight above a known ground point: only y is new. */
export function above(ground,px,py,offset){
  const [,sy]=toScreen(px,py,offset);
  return [ground[0],ground[0]+ground[2]-sy,ground[2]];
}
/** A point at a known height: x and z follow. */
export function atHeight(y,px,py,offset){
  const [sx,sy]=toScreen(px,py,offset);
  const s=sy+y;
  return [(s+sx/2)/2,y,(s-sx/2)/2];
}

/** A point in a known wall plane z=const at a known height: x from screen x alone. */
export function inPlaneZ(z,y,px,py,offset){const [sx]=toScreen(px,py,offset);return [sx/2+z,y,z];}
/** A point in a known wall plane x=const at a known height: z from screen x alone. */
export function inPlaneX(x,y,px,py,offset){const [sx]=toScreen(px,py,offset);return [x,y,x-sx/2];}

/* --------------------------------------------------------------- the solids */
// Each part is closed on its own, except the one face that another part covers.
function box(name,x0,y0,z0,x1,y1,z1,quads,{top=true,bottom=false}={}){
  const add=(kind,corners)=>quads.push({kind:`${name}-${kind}`,corners,part:name});
  if(top)add('top',[[x0,y1,z1],[x1,y1,z1],[x1,y1,z0],[x0,y1,z0]]);
  if(bottom)add('bottom',[[x0,y0,z0],[x1,y0,z0],[x1,y0,z1],[x0,y0,z1]]);
  add('z0',[[x1,y0,z0],[x0,y0,z0],[x0,y1,z0],[x1,y1,z0]]);
  add('z1',[[x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]]);
  add('x0',[[x0,y0,z0],[x0,y0,z1],[x0,y1,z1],[x0,y1,z0]]);
  add('x1',[[x1,y0,z1],[x1,y0,z0],[x1,y1,z0],[x1,y1,z1]]);
}
function brace({name,from,to,width,pixel},quads){
  const d=to.map((n,i)=>n-from[i]),length=Math.hypot(...d),up=d.map(n=>n/length);
  const h=Math.hypot(up[0],up[2]),right=h>1e-8?[up[2]/h,0,-up[0]/h]:[1,0,0];
  const back=[right[1]*up[2]-right[2]*up[1],right[2]*up[0]-right[0]*up[2],right[0]*up[1]-right[1]*up[0]];
  const start=quads.length;
  box(name,-width,-width,-width,width,length+width,width,quads,{bottom:true});
  for(const q of quads.slice(start)){
    q.corners=q.corners.map(([x,y,z])=>from.map((v,k)=>v+x*right[k]+y*up[k]+z*back[k]));
    q.scaffoldBrace=true;
    q.scaffoldPixel=pixel;
  }
}
/**
 * Pitched roof: ridge along z at x=m (axis 'z') or along x at z=m (axis 'x').
 * h0/h1 pull the ridge in from the z0/z1 (or x0/x1) end: 0 is a gable, more is a hip.
 */
function gable(name,x0,z0,x1,z1,eaves,ridge,axis,m,quads,h0=0,h1=0,cuts=[],bottom=false,open=false){
  const add=(kind,corners,opposite)=>{
    if(!open||!kind.startsWith('roof-'))quads.push({kind:`${name}-${kind}`,corners,part:name,opposite:opposite?`${name}-${opposite}`:undefined});
  };
  // A gable slab (a thin triangular prism standing on a wall top) closes itself.
  if(bottom)add('bottom',[[x0,eaves,z0],[x1,eaves,z0],[x1,eaves,z1],[x0,eaves,z1]]);
  if(cuts.length){
    // A roof over several cells: its eave edges must end where the cells' do,
    // so the two planes are cut at the cell breaks. Only a true gable is cut.
    if(h0||h1)throw new Error('cuts need a gable without hips');
    const lo=axis==='z'?z0:x0,hi=axis==='z'?z1:x1;
    const breaks=[lo,...cuts.filter(c=>c>lo+1e-9&&c<hi-1e-9).sort((a,b)=>a-b),hi];
    for(let k=0;k+1<breaks.length;k++){
      const a=breaks[k],b=breaks[k+1],sfx=`-${k}`;
      if(axis==='z'){
        add(`roof-x0${sfx}`,[[x0,eaves,a],[x0,eaves,b],[m,ridge,b],[m,ridge,a]],`roof-x1${sfx}`);
        add(`roof-x1${sfx}`,[[x1,eaves,b],[x1,eaves,a],[m,ridge,a],[m,ridge,b]],`roof-x0${sfx}`);
      }else{
        add(`roof-z0${sfx}`,[[b,eaves,z0],[a,eaves,z0],[a,ridge,m],[b,ridge,m]],`roof-z1${sfx}`);
        add(`roof-z1${sfx}`,[[a,eaves,z1],[b,eaves,z1],[b,ridge,m],[a,ridge,m]],`roof-z0${sfx}`);
      }
    }
    if(axis==='z'){add('end-z0',[[x1,eaves,z0],[x0,eaves,z0],[m,ridge,z0]]);add('end-z1',[[x0,eaves,z1],[x1,eaves,z1],[m,ridge,z1]]);}
    else{add('end-x0',[[x0,eaves,z0],[x0,eaves,z1],[x0,ridge,m]]);add('end-x1',[[x1,eaves,z1],[x1,eaves,z0],[x1,ridge,m]]);}
    return;
  }
  if(axis==='z'){
    const r0=z0+h0,r1=z1-h1;
    add('roof-x0',[[x0,eaves,z0],[x0,eaves,z1],[m,ridge,r1],[m,ridge,r0]],'roof-x1');
    add('roof-x1',[[x1,eaves,z1],[x1,eaves,z0],[m,ridge,r0],[m,ridge,r1]],'roof-x0');
    add('end-z0',[[x1,eaves,z0],[x0,eaves,z0],[m,ridge,r0]]);
    add('end-z1',[[x0,eaves,z1],[x1,eaves,z1],[m,ridge,r1]]);
  }else{
    const r0=x0+h0,r1=x1-h1;
    add('roof-z0',[[x1,eaves,z0],[x0,eaves,z0],[r0,ridge,m],[r1,ridge,m]],'roof-z1');
    add('roof-z1',[[x0,eaves,z1],[x1,eaves,z1],[r1,ridge,m],[r0,ridge,m]],'roof-z0');
    add('end-x0',[[x0,eaves,z0],[x0,eaves,z1],[r0,ridge,m]]);
    add('end-x1',[[x1,eaves,z1],[x1,eaves,z0],[r1,ridge,m]]);
  }
}
/**
 * Rectilinear cells: x breaks, z breaks and one height per cell (null = no cell;
 * {h, top:false} leaves the top to a roof part). Every top, bottom and wall edge
 * lies on the grid and walls are cut at every height the grid uses, so the
 * faces close a volume without T-junctions. An L-footprint, a set-back storey,
 * a lower wing or a parapet are all cells; nothing else is needed for them.
 */
function cells(name,xs,zs,y0,heights,quads,{bottom=true}={}){
  const nx=xs.length-1,nz=zs.length-1;
  const cell=(zi,xi)=>(zi<0||xi<0||zi>=nz||xi>=nx)?null:heights[zi][xi];
  const hOf=c=>c==null?null:typeof c==='number'?c:c.h;
  const levels=[...new Set([y0,...heights.flat().map(hOf).filter(v=>v!=null)])].sort((a,b)=>a-b);
  const add=(kind,corners,opposite)=>quads.push({kind:`${name}-${kind}`,corners,part:name,opposite:`${name}-${opposite}`});
  for(let zi=0;zi<nz;zi++)for(let xi=0;xi<nx;xi++){
    const c=cell(zi,xi);if(c==null)continue;
    const h=hOf(c),xa=xs[xi],xb=xs[xi+1],za=zs[zi],zb=zs[zi+1],id=`${zi}-${xi}`;
    if(h<=y0+1e-9){
      // A flat cell: one sheet at the base, no volume. Sheets are not part of
      // the closed solid and the watertight check leaves them out.
      add(`${id}-sheet`,[[xa,h,zb],[xb,h,zb],[xb,h,za],[xa,h,za]],`${id}-sheet`);
      quads[quads.length-1].sheet=true;
      continue;
    }
    if(c.top!==false)add(`${id}-top`,[[xa,h,zb],[xb,h,zb],[xb,h,za],[xa,h,za]],`${id}-bottom`);
    if(bottom)add(`${id}-bottom`,[[xa,y0,za],[xb,y0,za],[xb,y0,zb],[xa,y0,zb]],`${id}-top`);
    const sides={
      z0:{n:hOf(cell(zi-1,xi)),q:(lo,hi)=>[[xb,lo,za],[xa,lo,za],[xa,hi,za],[xb,hi,za]],opp:'z1'},
      z1:{n:hOf(cell(zi+1,xi)),q:(lo,hi)=>[[xa,lo,zb],[xb,lo,zb],[xb,hi,zb],[xa,hi,zb]],opp:'z0'},
      x0:{n:hOf(cell(zi,xi-1)),q:(lo,hi)=>[[xa,lo,za],[xa,lo,zb],[xa,hi,zb],[xa,hi,za]],opp:'x1'},
      x1:{n:hOf(cell(zi,xi+1)),q:(lo,hi)=>[[xb,lo,zb],[xb,lo,za],[xb,hi,za],[xb,hi,zb]],opp:'x0'},
    };
    for(const [side,s] of Object.entries(sides)){
      const lo=s.n==null?y0:s.n;if(h<=lo+1e-9)continue;
      const bands=[lo,...levels.filter(l=>l>lo+1e-9&&l<h-1e-9),h];
      for(let k=0;k+1<bands.length;k++){
        const suffix=bands.length>2?`-${k}`:'';
        add(`${id}-${side}${suffix}`,s.q(bands[k],bands[k+1]),`${id}-${s.opp}${suffix}`);
      }
    }
  }
}
/**
 * Mansard / truncated hip: the eave rectangle rises to a smaller top rectangle.
 * Four trapezoids and a flat top; the box below leaves its top to this part.
 */
function frustum(name,x0,z0,x1,z1,y0,X0,Z0,X1,Z1,y1,quads,bottom=false){
  const add=(kind,corners)=>quads.push({kind:`${name}-${kind}`,corners,part:name});
  if(bottom)add('bottom',[[x0,y0,z0],[x1,y0,z0],[x1,y0,z1],[x0,y0,z1]]);
  add('top',[[X0,y1,Z1],[X1,y1,Z1],[X1,y1,Z0],[X0,y1,Z0]]);
  add('z0',[[x1,y0,z0],[x0,y0,z0],[X0,y1,Z0],[X1,y1,Z0]]);
  add('z1',[[x0,y0,z1],[x1,y0,z1],[X1,y1,Z1],[X0,y1,Z1]]);
  add('x0',[[x0,y0,z0],[x0,y0,z1],[X0,y1,Z1],[X0,y1,Z0]]);
  add('x1',[[x1,y0,z1],[x1,y0,z0],[X1,y1,Z0],[X1,y1,Z1]]);
}

function loft({name,rings,quadCap},quads){
  const n=rings[0].length;
  const add=(key,corners,opposite)=>quads.push({kind:name+'-'+key,corners,part:name,opposite:opposite&&name+'-'+opposite});
  for(let layer=0;layer<rings.length-1;layer++){
    const a=rings[layer],b=rings[layer+1];
    for(let i=0;i<n;i++){
      const j=(i+1)%n;
      add(`band-${layer}-${i}`,[a[j],a[i],b[i],b[j]],`band-${layer}-${(i+n/2)%n}`);
    }
  }
  for(let i=1;i<n-1;i++){
    add('base-'+i,[rings[0][0],rings[0][i],rings[0][i+1]]);
    if(!quadCap)add('cap-'+i,[rings.at(-1)[0],rings.at(-1)[i+1],rings.at(-1)[i]]);
  }
  if(quadCap){const [a,b,c,d]=rings.at(-1);add('cap',[a,d,c,b]);}
}
/**
 * Shed roof: a block whose top slopes along z from hk at z=zk down to hf at
 * z=z1, leaning against a taller back block over z0..zk (hb; omit the block
 * with zk=z0). The faces are cut so that the two volumes share every edge
 * once: the back block's x0, x1 and z0 faces split at hk, its front face
 * exists only above the shed, the shed has no back face.
 */
function shed(name,x0,z0,x1,z1,zk,hb,hk,hf,quads,y0=0,top=true,frontTop=true){
  const add=(kind,corners)=>quads.push({kind:`${name}-${kind}`,corners,part:name});
  const join=frontTop?hk:hf;
  // the shed
  if(frontTop)add('roof',[[x0,hf,z1],[x1,hf,z1],[x1,hk,zk],[x0,hk,zk]]);
  add('z1',[[x0,y0,z1],[x1,y0,z1],[x1,hf,z1],[x0,hf,z1]]);
  add('x0',[[x0,y0,zk],[x0,y0,z1],[x0,hf,z1],[x0,join,zk]]);
  add('x1',[[x1,y0,z1],[x1,y0,zk],[x1,join,zk],[x1,hf,z1]]);
  add('bottom',[[x0,y0,zk],[x1,y0,zk],[x1,y0,z1],[x0,y0,z1]]);
  if(zk<=z0+1e-9){add('z0',[[x1,y0,z0],[x0,y0,z0],[x0,hk,z0],[x1,hk,z0]]);return;}
  // the back block
  if(top)add('top',[[x0,hb,zk],[x1,hb,zk],[x1,hb,z0],[x0,hb,z0]]);
  add('block-bottom',[[x0,y0,z0],[x1,y0,z0],[x1,y0,zk],[x0,y0,zk]]);
  add('z0-low',[[x1,y0,z0],[x0,y0,z0],[x0,hk,z0],[x1,hk,z0]]);
  add('z0-high',[[x1,hk,z0],[x0,hk,z0],[x0,hb,z0],[x1,hb,z0]]);
  if(join<hk)add('join',[[x0,join,zk],[x1,join,zk],[x1,hk,zk],[x0,hk,zk]]);
  add('front',[[x0,hk,zk],[x1,hk,zk],[x1,hb,zk],[x0,hb,zk]]);
  add('block-x0-low',[[x0,y0,z0],[x0,y0,zk],[x0,hk,zk],[x0,hk,z0]]);
  add('block-x0-high',[[x0,hk,z0],[x0,hk,zk],[x0,hb,zk],[x0,hb,z0]]);
  add('block-x1-low',[[x1,y0,zk],[x1,y0,z0],[x1,hk,z0],[x1,hk,zk]]);
  add('block-x1-high',[[x1,hk,zk],[x1,hk,z0],[x1,hb,z0],[x1,hb,zk]]);
}
// Six-corner L outline: the re-entrant corner continues through the roof.
function lMansard(p,quads){
  const {x0,x1,z0,z1,xa,zb,eaves,top,inset:i}=p;
  const lower=[[x0,0,z0],[x1,0,z0],[x1,0,zb],[xa,0,zb],[xa,0,z1],[x0,0,z1]];
  const upper=lower.map(([x,,z])=>[x,eaves,z]);
  const ix0=p.ix0??i,ix1=p.ix1??i,iz0=p.iz0??i,iz1=p.iz1??i;
  const roof=[[x0+ix0,top,z0+iz0],[x1-ix1,top,z0+iz0],[x1-ix1,top,zb-iz1],[xa-ix1,top,zb-iz1],[xa-ix1,top,z1-iz1],[x0+ix0,top,z1-iz1]];
  const add=(part,kind,corners)=>quads.push({part,kind:part+'-'+kind,corners});
  for(let k=0;k<6;k++){
    const n=(k+1)%6;
    add('walls','side-'+k,[lower[n],lower[k],upper[k],upper[n]]);
    add('roof','slope-'+k,[upper[n],upper[k],roof[k],roof[n]]);
  }
  for(const [n,ids] of [[0,[0,3,2,1]],[1,[0,5,3]],[2,[3,5,4]]]){
    if(!p.openTop)add('roof','top-'+n,ids.map(k=>roof[k]));
    add('walls','bottom-'+n,[...ids].reverse().map(k=>lower[k]));
  }
}
export function build(parts){
  const quads=[];
  for(const p of parts){
    const start=quads.length;
    if(p.kind==='box')box(p.name,p.x0,p.y0,p.z0,p.x1,p.y1,p.z1,quads,{top:p.top!==false,bottom:p.bottom===true});
    else if(p.kind==='brace')brace(p,quads);
    else if(p.kind==='gable')gable(p.name,p.x0,p.z0,p.x1,p.z1,p.eaves,p.ridge,p.axis,p.m,quads,p.h0??0,p.h1??0,p.cuts??[],p.bottom===true,p.open===true);
    else if(p.kind==='frustum')frustum(p.name,p.x0,p.z0,p.x1,p.z1,p.y0,p.X0,p.Z0,p.X1,p.Z1,p.y1,quads,p.bottom===true);
    else if(p.kind==='loft')loft(p,quads);
    else if(p.kind==='shed')shed(p.name,p.x0,p.z0,p.x1,p.z1,p.zk,p.hb,p.hk,p.hf,quads,p.y0??0,p.top!==false,p.frontTop!==false);
    else if(p.kind==='cells')cells(p.name,p.xs,p.zs,p.y0??0,p.heights,quads,{bottom:p.bottom!==false});
    else if(p.kind==='l-mansard')lMansard(p,quads);
    // Faces modelled elsewhere (Blender OBJ), already in trace units and winding.
    else if(p.kind==='mesh')for(const [i,corners] of p.faces.entries())quads.push({part:p.name,kind:`${p.name}-f${i}`,corners});
    else throw new Error(`unknown part ${p.kind}`);
    if(p.topAt)for(const q of quads.slice(start)){
      q.corners=q.corners.map(([x,y,z])=>[x,y===p.y1?p.topAt(x,z):y,z]);
      q.mirrorOpposite=true;
    }
    if(p.ridgeAt)for(const q of quads.slice(start))
      q.corners=q.corners.map(([x,y,z])=>[x,y===p.ridge?p.ridgeAt(x,z):y,z]);
    if(p.pixelAligned)for(const q of quads.slice(start))q.pixelAligned=true;
    if(p.setback)for(const q of quads.slice(start))q.corners=q.corners.map(([x,y,z])=>{
      if(y<=p.hk)return [x,y,z];
      const upper=(y-p.hk)/(p.hb-p.hk),height=y-(p.hb-p.right)*(x-p.x0)/(p.x1-p.x0)*upper;
      return [x,height,z-p.setback*(height-p.hk)/(p.hb-p.hk)*(z-p.z0)/(p.zk-p.z0)];
    });
  }
  for(const q of quads){
    q.normal=faceNormal(q.corners[0],q.corners[1],q.corners[2]);
    if(q.opposite)continue;
    const [a,b]=q.kind.split(/-(?=[^-]+$)/);
    const flip={x0:'x1',x1:'x0',z0:'z1',z1:'z0',top:'top',bottom:'bottom'}[b];
    q.opposite=`${a}-${flip}`;
  }
  return quads;
}

/* ------------------------------------------------------------- measuring */
export function maskOf(quads,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const q of quads){
    const p=q.corners.map(project);
    const tris=p.length===4?[[0,1,2],[0,2,3]]:[[0,1,2]];
    for(const t of tris){
      const a=p[t[0]],b=p[t[1]],c=p[t[2]];
      const area=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]);
      if(Math.abs(area)<1e-9)continue;
      const xs=[a[0],b[0],c[0]],ys=[a[1],b[1],c[1]];
      for(let y=Math.floor(Math.min(...ys));y<=Math.ceil(Math.max(...ys));y++)
      for(let x=Math.floor(Math.min(...xs));x<=Math.ceil(Math.max(...xs));x++){
        const px=x+0.5,py=y+0.5;
        const w0=((b[0]-px)*(c[1]-py)-(c[0]-px)*(b[1]-py))/area;
        const w1=((c[0]-px)*(a[1]-py)-(a[0]-px)*(c[1]-py))/area;
        if(w0<-1e-6||w1<-1e-6||1-w0-w1<-1e-6)continue;
        const sx=x-frame.left,sy=y-frame.top;
        if(sx>=0&&sy>=0&&sx<frame.width&&sy<frame.height)mask[sy*frame.width+sx]=1;
      }
    }
  }
  return mask;
}
export const iou=(a,b)=>{let both=0,either=0;for(let i=0;i<a.length;i++){if(a[i]&&b[i])both++;if(a[i]||b[i])either++;}return either?both/either:0;};

/* ------------------------------------------------------------- the pixels */
// The projection looks along v=(1,2,1): points that differ by a multiple of v
// share a screen point, and p.v grows toward the viewer. A face texel takes the
// drawing's pixel only where no other face of the solid is nearer on that ray;
// elsewhere it stays empty and is later filled from its own neighbours, so the
// roof behind a chimney or a set-back storey does not carry the storey's wall.
const depth=([x,y,z])=>x+2*y+z;
/** Every face the view ray through a screen point meets, with the 3D point hit. */
function hitsAt(screen,quads,self=null,eps=1e-6){
  const hits=[];
  for(const q of quads){
    if(q===self)continue;
    const p=q.corners.map(project);
    const tris=p.length===4?[[0,1,2],[0,2,3]]:[[0,1,2]];
    for(const t of tris){
      const a=p[t[0]],b=p[t[1]],c=p[t[2]];
      const area=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]);
      if(Math.abs(area)<1e-9)continue;
      const w0=((b[0]-screen[0])*(c[1]-screen[1])-(c[0]-screen[0])*(b[1]-screen[1]))/area;
      const w1=((c[0]-screen[0])*(a[1]-screen[1])-(a[0]-screen[0])*(c[1]-screen[1]))/area;
      const w2=1-w0-w1;
      if(w0<eps||w1<eps||w2<eps)continue;
      const A=q.corners[t[0]],B=q.corners[t[1]],C=q.corners[t[2]];
      const hit=[0,1,2].map(k=>w0*A[k]+w1*B[k]+w2*C[k]);
      hits.push({quad:q,point:hit,depth:depth(hit)});
    }
  }
  return hits;
}
function nearerFaceAt(point,screen,quads,self){
  const d=depth(point);
  return hitsAt(screen,quads,self).some(h=>h.depth>d+1e-6);
}
/** The faces that share screen area with a face and reach nearer than its farthest corner. */
function facesOver(quad,quads){
  const box=corners=>{
    let l=Infinity,r=-Infinity,t=Infinity,b=-Infinity,near=-Infinity,far=Infinity;
    for(const [x,y,z] of corners){
      const u=(x-z)*2,v=x+z-y,d=x+2*y+z;
      if(u<l)l=u;if(u>r)r=u;if(v<t)t=v;if(v>b)b=v;if(d>near)near=d;if(d<far)far=d;
    }
    return {l,r,t,b,near,far};
  };
  // A triangle is sampled over its whole parallelogram, so that counts too.
  const [a,b,c]=quad.corners,e=1e-3;
  const own=box(quad.corners.length===3?[a,b,c,a.map((v,k)=>v+c[k]-b[k])]:quad.corners);
  return quads.filter(q=>{const o=box(q.corners);return o.l<own.r+e&&o.r>own.l-e&&o.t<own.b+e&&o.b>own.t-e&&o.near>own.far-e;});
}
/** The nearest surface of the solid under a screen point, or null. */
export function surfaceAt(screen,quads){
  let best=null;
  for(const h of hitsAt(screen,quads,null,-1e-6))if(!best||h.depth>best.depth)best=h;
  return best;
}

/* ---------------------------------------------------------------- posts */
/**
 * Thin vertical things the drawing shows above the traced solid: scaffold
 * poles, posts, pillars. They are read from the drawing's residual, i.e. the
 * pixels the solid does not cover: each narrow vertical cluster is one post.
 * Its foot stands on whatever surface of the solid lies under its lowest
 * pixel (the view ray through that pixel hits a face of the solid; that 3D
 * point is the foot), its height follows from its top pixel, its thickness
 * from the cluster's width (a square post of side c spans 4c pixels). A foot
 * the solid hides cannot be told from one on the near wall; the silhouette is
 * the same either way. Allowed below one unit since 8. 11. (user decision).
 */
export function readPosts(want,quads,frame,{maxWidth=4,minHeight=3,split=0}={}){
  const {width,height}=frame;
  const mask=maskOf(quads,frame);
  const residual=new Uint8Array(width*height);
  for(let i=0;i<residual.length;i++)residual[i]=want[i]&&!mask[i]?1:0;
  const seen=new Uint8Array(width*height),posts=[];
  for(let start=0;start<residual.length;start++){
    if(!residual[start]||seen[start])continue;
    const cells=[],stack=[start];seen[start]=1;
    while(stack.length){const i=stack.pop();cells.push(i);const x=i%width,y=(i-x)/width;
      for(const [dx,dy] of [[1,0],[-1,0],[0,1],[0,-1]]){const nx=x+dx,ny=y+dy;if(nx<0||ny<0||nx>=width||ny>=height)continue;const j=ny*width+nx;if(residual[j]&&!seen[j]){seen[j]=1;stack.push(j);}}}
    const xs=cells.map(i=>i%width),ys=cells.map(i=>(i-i%width)/width);
    const x0=Math.min(...xs),x1=Math.max(...xs),y0=Math.min(...ys),y1=Math.max(...ys);
    const w=x1-x0+1,h=y1-y0+1;
    if(h<minHeight)continue;
    // A cluster wider than one post is several standing side by side
    // (split px each); each band is read on its own.
    const bands=w>maxWidth?(split?Math.max(1,Math.round(w/split)):0):1;
    if(!bands)continue;
    for(let k=0;k<bands;k++){
      const bx0=x0+Math.floor(k*w/bands),bx1=x0+Math.floor((k+1)*w/bands)-1;
      const part=cells.filter(i=>{const x=i%width;return x>=bx0&&x<=bx1;});
      if(!part.length)continue;
      const ys2=part.map(i=>(i-i%width)/width),top0=Math.min(...ys2),bottom0=Math.max(...ys2);
      if(bottom0-top0+1<bx1-bx0+1)continue;   // wider than tall: not a post
      // The foot: the surface under the band's bottom-centre pixel.
      const bottom=part.filter(i=>(i-i%width)/width===bottom0).map(i=>i%width);
      const cx=(Math.min(...bottom)+Math.max(...bottom))/2+0.5;
      let foot=null;
      for(let dy=1;dy<=3&&!foot;dy++)foot=surfaceAt([cx+frame.left,bottom0+dy+frame.top],quads);
      if(!foot)continue;
      const c=Math.max(0.25,Math.round((bx1-bx0+1)/4*4)/4);
      const [bx,by,bz]=foot.point;
      const top=by+(project(foot.point)[1]-(top0+0.5+frame.top));
      if(top-by<0.5)continue;
      posts.push({x:+bx.toFixed(3),y:+by.toFixed(3),z:+bz.toFixed(3),top:+top.toFixed(3),size:c,pixels:part.length,on:foot.quad.kind});
    }
  }
  return posts;
}
/** Box parts for posts read into a geometry. */
export function postParts(posts=[]){
  return posts.map((p,i)=>({kind:'box',name:`post${i}`,x0:p.x-p.size/2,y0:p.y,z0:p.z-p.size/2,x1:p.x+p.size/2,y1:p.top,z1:p.z+p.size/2,bottom:true}));
}
/** After snapping: read the posts the trace asks for and add them to the geometry. */
export function withPosts(trace,g,want,frame){
  if(!trace.posts)return g;
  const base=build(trace.parts({...g,posts:[]}));
  return {...g,posts:readPosts(want,base,frame,trace.posts===true?{}:trace.posts)};
}

/** Read the opaque runs on the front and rear planes of an open frame.
 * The spans give the architectural footprint for each bank of uprights.
 * Runs become narrow, closed beams with depth, including the return faces.
 */
export function scaffoldParts(spans,source,occupied,frame,base){
  const beams=[];
  for(const {columns:[first,last],footprint:[x0,z0,x1,z1],returnRow} of spans){
    for(let px=first;px<last;px++){
      const s=(frame.left+px+.5)/2;
      let start=-1;
      for(let py=0;py<=frame.height;py++){
        const at=py*frame.width+px,on=py<frame.height&&source[at]&&!occupied[at];
        if(on&&start<0)start=py;
        if(!on&&start>=0){
          const rear=start<returnRow;
          const x=rear?Math.max(x0,z0+s):Math.min(x1,z1+s),z=x-s;
          const alongZ=x===(rear?x0:x1),dx=alongZ?.095:.25,dz=alongZ?.25:.095;
          const depth=x+z-frame.top,shift=Math.max(0,(py-depth)/2);
          beams.push({...closedBox('scaffold-'+px+'-'+start,x+shift-dx,depth-py+2*shift,z+shift-dz,
            x+shift+dx,depth-start+2*shift,z+shift+dz),pixelAligned:true,pixel:[px,start]});
          start=-1;
        }
      }
    }
  }
  return [...beams,...scaffoldBraces(base,beams)];
}

/** Join unsupported runs to the nearest structural component with a brace.
 * The ends sit inside the load-bearing members instead of floating when
 * the frame is turned away from the source view.
 */
function scaffoldBraces(base,beams){
  const parts=[...base,...beams],braces=[];
  const bounds=parts.map(p=>[[p.x0,p.y0,p.z0],[p.x1,p.y1,p.z1]]);
  const supported=new Set(parts.flatMap((p,i)=>p.y0<=1e-8?[i]:[]));
  const pairs=[];
  for(let i=0;i<parts.length;i++)for(let j=0;j<i;j++){
    const [a,b]=bounds[i],[c,d]=bounds[j];
    const from=[],to=[];
    for(let axis=0;axis<3;axis++){
      if(b[axis]<c[axis]){from.push(b[axis]);to.push(c[axis]);}
      else if(d[axis]<a[axis]){from.push(a[axis]);to.push(d[axis]);}
      else{const middle=(Math.max(a[axis],c[axis])+Math.min(b[axis],d[axis]))/2;from.push(middle);to.push(middle);}
    }
    pairs.push({i,j,from,to,gap:Math.hypot(...from.map((n,k)=>n-to[k]))});
  }
  pairs.sort((a,b)=>a.gap-b.gap);
  while(supported.size<parts.length){
    const {i,j,from,to,gap}=pairs.find(({i,j})=>supported.has(i)!==supported.has(j));
    supported.add(i);supported.add(j);
    if(gap>1e-8)braces.push({kind:'brace',name:'brace-'+braces.length,from,to,width:.09,pixel:parts[i].pixel??parts[j].pixel});
  }
  return braces;
}
/**
 * The drawing's silhouette with its holes closed: a transparent pixel that the
 * outline encloses (a window of a bare frame, a gap between rafters) is an
 * opening in a face, not a notch in the solid. The solid is measured against
 * this mask; the openings go into the texture as transparent texels.
 */
export function closedMask(want,width,height){
  const outside=new Uint8Array(width*height),stack=[];
  const push=(x,y)=>{if(x<0||y<0||x>=width||y>=height)return;const i=y*width+x;if(outside[i]||want[i])return;outside[i]=1;stack.push(i);};
  for(let x=0;x<width;x++){push(x,0);push(x,height-1);}
  for(let y=0;y<height;y++){push(0,y);push(width-1,y);}
  while(stack.length){const i=stack.pop(),x=i%width,y=(i-x)/width;push(x-1,y);push(x+1,y);push(x,y-1);push(x,y+1);}
  const closed=new Uint8Array(width*height);
  for(let i=0;i<closed.length;i++)closed[i]=outside[i]?0:1;
  return closed;
}
/** Fill a face's empty texels from their own neighbours; openings stay open. */
export function fillTexture(texture){
  const {width,height,rgba}=texture,open=texture.open??new Uint8Array(width*height);
  for(let pass=0;pass<width+height;pass++){
    let holes=0;const copy=Buffer.from(rgba);
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const i=y*width+x,at=i*4;if(open[i]||copy[at+3]>=250)continue;holes++;
      let r=0,g=0,b=0,n=0;
      for(const [dx,dy] of [[0,-1],[0,1],[-1,0],[1,0]]){const nx=x+dx,ny=y+dy;if(nx<0||ny<0||nx>=width||ny>=height)continue;const j=ny*width+nx;if(open[j]||copy[j*4+3]<250)continue;r+=copy[j*4];g+=copy[j*4+1];b+=copy[j*4+2];n++;}
      if(!n)continue;rgba[at]=Math.round(r/n);rgba[at+1]=Math.round(g/n);rgba[at+2]=Math.round(b/n);rgba[at+3]=255;
    }
    if(!holes)break;
  }
  return texture;
}
/**
 * Level pixel rows on an upright wall. The drawing steps a slanted wall one
 * pixel at a time; copied as is, those steps lean the wrong way on a mirrored
 * wall. Here every row of pixels has one height on the wall. Pixel centres keep
 * their own pixel, so the original view does not change.
 */
function wallCells(quad,sprite,frame){
  const [nx,ny,nz]=quad.normal,along=[-nz,0,nx],[ax]=project(along);
  if(Math.abs(ny)>1e-6||Math.abs(ax)<1e-6)return null;
  const p0=quad.corners[0],s0=project([p0[0],0,p0[2]]),slope=project(along)[1]/ax;
  const across=quad.corners.map(c=>project(c)[0]),aligned=Math.abs(Math.abs(slope)-.5)<1e-6;
  // Narrow slanted facets (chimneys, bays) and the rims of flat pads have no rows to level.
  const heights=quad.corners.map(c=>c[1]);
  if(Math.max(...heights)-Math.min(...heights)<1.5)return null;
  if(!aligned&&Math.max(...across)-Math.min(...across)<10)return null;
  const line=column=>s0[1]+slope*(column+frame.left+.5-s0[0])-frame.top;
  const cellAt=(sx,h,phase)=>{
    const column=Math.floor(sx-frame.left);
    return [column,Math.floor(line(column)+phase)-1-Math.floor(h+phase-.5)];
  };
  // Of the possible positions of the steps, take the one that keeps rows of windows together.
  const xs=quad.corners.map(c=>project(c)[0]),hs=quad.corners.map(c=>c[1]);
  let phase=0,least=Infinity;
  // On walls along the tile only two positions exist; keep them a quarter pixel away from rounding ties.
  const first=(((.25-line(0))%.5)+.5)%.5;
  for(const tried of aligned?[first,first+.5]:[0,.25,.5,.75]){
    let rough=0;
    for(let h=Math.min(...hs)+.5;h<Math.max(...hs);h++)for(let sx=Math.min(...xs)+.5;sx<Math.max(...xs)-1;sx++){
      const [a,b]=[sx,sx+1].map(x=>{const [px,py]=cellAt(x,h,tried);return px<0||py<0||px>=sprite.width||py>=sprite.height?-1:(py*sprite.width+px)*4;});
      if(a<0||b<0||sprite.rgba[a+3]<250||sprite.rgba[b+3]<250)continue;
      for(let k=0;k<3;k++)rough+=Math.abs(sprite.rgba[a+k]-sprite.rgba[b+k]);
    }
    if(rough<least){least=rough;phase=tried;}
  }
  return (point,[sx])=>{
    const [px,py]=cellAt(sx,point[1],phase),move=(px+frame.left+.5-sx)/ax;
    return {px,py,point:[point[0]+along[0]*move,line(px)-py-.5,point[2]+along[2]*move]};
  };
}
/**
 * skin() of the prototype, but a texel another face hides stays empty, and a
 * texel whose source pixel is transparent inside the closed silhouette is an
 * opening (alpha 0, kept open by fillTexture).
 */
export function skinVisible(quad,quads,sprite,frame,closed=null){
  const [a,b,c]=quad.corners;
  const e1=[b[0]-a[0],b[1]-a[1],b[2]-a[2]];
  const e2=[c[0]-b[0],c[1]-b[1],c[2]-b[2]];
  const len=v=>Math.hypot(v[0],v[1]/2,v[2]);
  const density=quad.uvDensity??2;
  const tw=Math.max(1,Math.round(len(e1)*density)),th=Math.max(1,Math.round(len(e2)*density));
  const rgba=Buffer.alloc(tw*th*4),open=new Uint8Array(tw*th);
  const owners=sprite.owner?new Set():null;
  let painted=0,hidden=0,opened=0;
  const near=facesOver(quad,quads),level=quad.wallCells?wallCells(quad,sprite,frame):null;
  for(let ty=0;ty<th;ty++)for(let tx=0;tx<tw;tx++){
    const u=(tx+0.5)/tw,v=(ty+0.5)/th;
    const d=quad.corners[3];
    const point=d?[0,1,2].map(k=>u>=v?a[k]+(u-v)*(b[k]-a[k])+v*(c[k]-a[k]):a[k]+u*(c[k]-a[k])+(v-u)*(d[k]-a[k]))
      :[0,1,2].map(k=>a[k]+e1[k]*u+e2[k]*v);
    const screen=project(point),cell=level?.(point,screen);
    if(cell?nearerFaceAt(cell.point,project(cell.point),near,quad):nearerFaceAt(point,screen,near,quad)){hidden++;continue;}
    const sample=quad.pixelAligned||quad.samplePixelCells?Math.floor:Math.round;
    const px=cell?cell.px:sample(screen[0]-frame.left),py=cell?cell.py:sample(screen[1]-frame.top);
    if(px<0||py<0||px>=sprite.width||py>=sprite.height)continue;
    const src=(py*sprite.width+px)*4;
    if(sprite.rgba[src+3]<250){if(closed&&closed[py*sprite.width+px]){open[ty*tw+tx]=1;opened++;}continue;}
    const at=(ty*tw+tx)*4;
    rgba.set(sprite.rgba.subarray(src,src+3),at);rgba[at+3]=255;painted++;
    if(owners)owners.add(sprite.owner(px,py).sprite.id);
  }
  return {width:tw,height:th,rgba,open,coverage:painted/(tw*th),hidden:hidden/(tw*th),openings:opened/(tw*th),source_sprites:owners?[...owners]:undefined};
}
/** Which seen face an unseen one mirrors: its named opposite, else any face of its part facing the other way. */
export function borrowFrom(q,quads,skins){
  if(skins.has(q.opposite))return q.opposite;
  const o=quads.find(f=>f.seen&&f.part===q.part&&f.normal[0]*q.normal[0]+f.normal[1]*q.normal[1]+f.normal[2]*q.normal[2]<-0.999);
  if(o)return o.kind;
  // Opposite roof slopes both face upward; negating the complete normal
  // would search for a downward face rather than the other roof pitch.
  const roof=q.normal[1]>0?quads.find(f=>f.seen&&f.part===q.part&&skins.has(f.kind)&&
    -f.normal[0]*q.normal[0]+f.normal[1]*q.normal[1]-f.normal[2]*q.normal[2]>.999):null;
  if(roof)return roof.kind;
  // Asymmetric mansard pitches can have different elevations. Their roof
  // orientation still follows the opposite horizontal direction.
  const horizontal=Math.hypot(q.normal[0],q.normal[2]);
  if(q.part!=='roof'||q.normal[1]<=0||horizontal<1e-9)return null;
  const slopes=quads.filter(f=>f.seen&&f.part===q.part&&f.normal[1]>0&&skins.has(f.kind)&&
    f.normal[0]*q.normal[0]+f.normal[2]*q.normal[2]<-.999*horizontal*Math.hypot(f.normal[0],f.normal[2]));
  return slopes.reduce((longest,f)=>!longest||skins.get(f.kind).width>skins.get(longest).width?f.kind:longest,null);
}

/** Copy opposite wall texels in world coordinates, across cell boundaries.
 * A small roof-storey band must never be stretched over the ground floors.
 */
export function borrowSkin(q,quads,skins){
  const horizontal=Math.hypot(q.normal[0],q.normal[2]);
  const candidates=quads.filter(f=>f.seen&&f.part===q.part&&skins.has(f.kind)&&
    horizontal>0&&(f.normal[0]*q.normal[0]+f.normal[2]*q.normal[2])/(horizontal*Math.hypot(f.normal[0],f.normal[2]))<-.999);
  const axis=Math.abs(q.normal[0])>.999?0:Math.abs(q.normal[2])>.999?2:null;
  if(q.mirrorOpposite||axis==null||Math.abs(q.normal[1])>1e-6||!candidates.length){
    const source=borrowFrom(q,quads,skins),from=skins.get(source);
    return {texture:from?mirror(from):{width:1,height:1,rgba:Buffer.from([150,150,150,255])},sources:from?[source]:[],mode:'opposite-face'};
  }
  const tangent=axis===0?2:0,[a,b,c,d]=q.corners,u=b.map((n,k)=>n-a[k]),v=c.map((n,k)=>n-b[k]);
  const size=e=>Math.max(1,Math.round(Math.hypot(e[0],e[1]/2,e[2])*(q.wallCells?q.uvDensity??2:2)));
  const width=size(u),height=size(v),rgba=Buffer.alloc(width*height*4),sources=new Set();
  const faces=candidates.map(f=>({f,lo:[0,1,2].map(k=>Math.min(...f.corners.map(p=>p[k]))),hi:[0,1,2].map(k=>Math.max(...f.corners.map(p=>p[k])))}));
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const pu=(x+.5)/width,pv=(y+.5)/height;
    const p=a.map((n,k)=>d?(pu>=pv?n+(pu-pv)*(b[k]-n)+pv*(c[k]-n):n+pu*(c[k]-n)+(pv-pu)*(d[k]-n)):n+u[k]*pu+v[k]*pv);
    // Prefer the wall covering this floor and horizontal coordinate. The
    // outermost plane wins when a set-back roof storey also faces the camera.
    let best=null,score=Infinity;
    for(const face of faces){
      const gap=k=>Math.max(face.lo[k]-p[k],0,p[k]-face.hi[k]);
      const d=gap(1)**2+gap(tangent)**2;
      if(d<score-1e-9||(Math.abs(d-score)<1e-9&&face.hi[axis]>(best?.hi[axis]??-Infinity))){best=face;score=d;}
    }
    const f=best.f,t=skins.get(f.kind),point=[tangent,1].map(k=>Math.max(best.lo[k],Math.min(best.hi[k],p[k])));
    const coords=f.corners.map(v=>[v[tangent],v[1]]),uvs=[[0,0],[1,0],[1,1],[0,1]];
    let mapped=null,penalty=Infinity;
    for(const ids of f.corners.length===4?[[0,1,2],[0,2,3]]:[[0,1,2]]){
      const [a,b,c]=ids.map(i=>coords[i]),ex=b[0]-a[0],ey=b[1]-a[1],fx=c[0]-a[0],fy=c[1]-a[1],det=ex*fy-ey*fx;
      if(Math.abs(det)<1e-10)continue;
      const dx=point[0]-a[0],dy=point[1]-a[1],s=(dx*fy-dy*fx)/det,v=(ex*dy-ey*dx)/det,weights=[1-s-v,s,v];
      const outside=weights.reduce((n,w)=>n+Math.max(0,-w),0);
      if(outside<penalty){penalty=outside;mapped=[0,1].map(k=>weights.reduce((n,w,i)=>n+w*uvs[ids[i]][k],0));}
    }
    const [s,tv]=mapped;
    const tx=Math.max(0,Math.min(t.width-1,Math.floor(s*t.width))),ty=Math.max(0,Math.min(t.height-1,Math.floor(tv*t.height)));
    const at=(ty*t.width+tx)*4;t.rgba.copy(rgba,(y*width+x)*4,at,at+4);sources.add(f.kind);
  }
  return {texture:{width,height,rgba},sources:[...sources],mode:'world-aligned-opposite-facade'};
}

/* ---------------------------------------------------------------- the trace */
// Root 25, sprite 1496, 26x29 px, offset (-14,-10). Corner pixels read off the
// hue map (build/v2/SPRITE-TRACE-20261108/hue.mjs), pixel centres:
//   D  bottom corner        (10.5, 28.5)   = (x1, 0, z1)
//   C  right eave corner    (25.5, 10.0)   = (x1, eaves, z0)   wall edge x=25, y 10..21
//   A  left eave corner     ( 0.5, 13.0)   = (x0, eaves, z1)   wall edge x=0,  y 13..24
//   B  front eave corner    (10.5, 17.5)   = (x1, eaves, z1)   roof/wall line (25,10)->(10,18) is 2:1
//   R1 ridge, z1 end        ( 5.0,  8.0)   left outline turns from 2:1 (ridge) to 1:1 (gable slope)
//   R0 ridge, z0 end        (17.0,  1.5)   the ridge line stops short of the top
//                                          corner; the outline then runs (17,1)->(25.5,10),
//                                          an 8:8.5 hip edge, not the 2:1 ridge -> half-hip
export const TRACES={
  25:{sprite:1496,read(offset){
    const D=onGround(10.5,28.5,offset);
    const B=above(D,10.5,17.5,offset);
    const eaves=B[1];
    // C is on the x1 wall and A on the z1 wall: one free coordinate each.
    const C=inPlaneX(D[0],eaves,25.5,10.0,offset);
    const A=inPlaneZ(D[2],eaves,0.5,13.0,offset);
    // Ridge: R1 lies in the z1 gable plane (z=z1), so from the screen point
    // and z, x and y follow: sx = 2(x-z), sy = x+z-y.
    const [sx,sy]=toScreen(5.0,8.0,offset);
    const z1=D[2],x1=D[0],x0=A[0],z0=C[2];
    const xm=sx/2+z1,ridge=xm+z1-sy;
    // The ridge line (5,8)->(15,3) continues to (19,1); the drawing then stands
    // 2 px above it at x=16..18, with a vertical left edge: a chimney on the
    // ridge, one and a half units square, two units above the ridge.
    const [cx]=toScreen(17.0,0.5,offset);
    const zc=xm-cx/2; // chimney centre on the ridge, from its screen x alone
    // Raster convention: a pixel-art outline runs through pixel centres, so the
    // corners are used exactly as read and the raster test is inclusive.
    return {points:{A,B,C,D,R1:[xm,ridge,z1],CH:[xm,ridge+2,zc]},x0,x1,z0,z1,eaves,ridge,xm,chimney:{x:xm,z:zc,size:1.5,top:ridge+2}};
  },
  parts(g){
    return [
      {kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1,top:false,bottom:true},
      {kind:'gable',name:'roof',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.z1,eaves:g.eaves,ridge:g.ridge,axis:'z',m:g.xm},
      {kind:'box',name:'chimney',x0:g.chimney.x-g.chimney.size/2,y0:g.eaves,z0:g.chimney.z-g.chimney.size/2,
        x1:g.chimney.x+g.chimney.size/2,y1:g.chimney.top,z1:g.chimney.z+g.chimney.size/2,bottom:true},
    ];
  }},
};


/* ------------------------------------------------- further traced houses */
// Pixel coordinates are centres read from build/v2/SPRITE-TRACE-20261108/outline.mjs
// (per-row and per-column extents) and the hue maps.
Object.assign(TRACES,{
  // OFFICE BLOCK 2, sprite 1460, 52x61, offset -25/-33. A flat-roofed box: the
  // outline is a hexagon with 2:1 top edges meeting at (25.5,0.5), the left
  // wall edge is column 0 rows 12..48, the right wall edge column 51 rows 12..48,
  // the bottom corner is between columns 25 and 26 on row 60.
  13:{sprite:1460,read(offset){
    const D=onGround(26,60.5,offset);
    const G=inPlaneZ(D[2],0,0.5,48.5,offset);          // (x0,0,z1)
    const A=above(G,0.5,12.5,offset);                  // (x0,h,z1)
    const h=A[1];
    const C=inPlaneX(D[0],h,51.5,12.5,offset);         // (x1,h,z0)
    return {points:{D,G,A,C},x0:G[0],x1:D[0],z0:C[2],z1:D[2],eaves:h};
  },parts(g){return [{kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1,top:true,bottom:true}];}},

  // WAREHOUSE 1, sprite 1475. The back edge has two peaks five rows apart,
  // with a valley between them. The ridges run towards the near end wall.
  18:{sprite:1475,uvDensity:6,groundContact:true,mirroredRoofSlopes:['roof-0-roof-x0','roof-1-roof-x0'],read(offset){
    const D=onGround(22,43.5,offset);
    const G=inPlaneZ(D[2],0,0.5,33.5,offset);
    return {x0:G[0],x1:D[0],z0:-.625,z1:D[2],eaves:19,ridge:21.75};
  },parts(g){return [
    {kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1,top:false,bottom:true},
    ...warehouseBays(g,g.z0,g.z1,'roof'),
  ];}},

  // TOWN HOUSES 1, sprite 1446, 26x29, offset -14/-5. Gable along x: the roof
  // plane lies over the left (z1) wall and the right (x1) wall carries the gable.
  // Left wall column 0 rows 10..21; right wall column 25 rows 13..24; bottom
  // corner (15.5,28.5); ridge line runs 2:1 from (5.5,0.5) to (20.5,8).
  6:{sprite:1446,read(offset){
    const D=onGround(15.5,28.5,offset);
    const G=inPlaneZ(D[2],0,0.5,21.5,offset);
    const A=above(G,0.5,10.5,offset);
    const eaves=A[1];
    const C=inPlaneX(D[0],eaves,25.5,13.5,offset);
    const z0=C[2],z1=D[2],x0=G[0],x1=D[0],zm=(z0+z1)/2;
    // R0 on the ridge (z=zm): x from screen x, ridge height from screen y.
    const [sx,sy]=toScreen(5.5,0.5,offset);
    const xr=sx/2+zm,ridge=xr+zm-sy;
    return {points:{D,G,A,C,R0:[xr,ridge,zm]},x0,x1,z0,z1,eaves,ridge,zm,h0:Math.max(0,xr-x0)};
  },parts(g){return [
    {kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1,top:false,bottom:true},
    {kind:'gable',name:'roof',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.z1,eaves:g.eaves,ridge:g.ridge,axis:'x',m:g.zm,h0:g.h0},
  ];}},
});


Object.assign(TRACES,{
  // FLATS 1, sprite 1523, 40x38, offset -19/-18. A flat box whose near ground
  // corner is not drawn: the sprite stops at row 37 with a straight bottom. Both
  // side ground corners are drawn (column 0 and column 39, rows 9..33), and the
  // top edges are 2:1 from (19.5,0.5), so the box is read from the sides.
  27:{sprite:1523,read(offset){
    const G=onGround(0.5,33.5,offset);                 // (x0,0,z1)
    const Cg=onGround(39.5,33.5,offset);               // (x1,0,z0)
    const A=above(G,0.5,9.5,offset);
    return {points:{G,Cg,A},x0:G[0],x1:Cg[0],z0:Cg[2],z1:G[2],eaves:A[1]};
  },parts(g){return [{kind:'cells',name:'walls',xs:[g.x0,g.x1-2,g.x1],zs:[g.z0,g.z1-2,g.z1],heights:[[g.eaves,g.eaves],[g.eaves,null]]}];}},
});

/* ------------------------------------------- houses that need cells */
Object.assign(TRACES,{
  // TALL OFFICE BLOCK, sprite 1423, 65x76, offset -32/-45. A 16x16 box read from
  // its three ground corners (left column 0 rows 17..60, bottom corner (32.5,75.5),
  // right column 64 rows 21..60); its top at the left corner row 17. The light
  // band along the roof edge is a cornice drawn on the top, not a parapet: the
  // deck's own left corner (6,16.5) sits at the same height. The set-back storey:
  // its left corner foot is the kink of the deck/wall boundary at (20.5,12), its
  // front corner foot the kink at (45,24), both at roof height; its top-left edge
  // runs 12 px from that corner to the apex (32.5,0.5), i.e. six units of z.
  0:{sprite:1423,uvDensity:6,groundContact:true,steps:{xp0:0.25,zp0:0.25,x1p:0.25,z1p:0.25,hp:0.5},
    // At 180 degrees, z0 is the left wall. Its atlas columns run in screen order.
    rearFacadeContinuation:{source:'walls-1-0-x0',bayStart:5,bayWidth:6,
      faces:['walls-0-2-z0','walls-0-1-z0','walls-0-0-z0']},
    rearRoofSwatch:{face:'walls-0-0-top',source:'walls-0-1-top',fill:'walls-0-1-top',pixels:[
      [15,16],[17,17],[18,18],[20,19],[17,16],[18,17],[20,18],[22,19],
      [19,18],[21,19],[23,20],[25,21],[23,19],[24,20],[26,21],[27,22],
    ]},read(offset){
    const G=onGround(0.5,60.0,offset);                    // (x0,0,z1)
    const D=inPlaneZ(G[2],0,32.5,75.5,offset);            // (x1,0,z1)
    const Cg=inPlaneX(D[0],0,64.5,60.0,offset);           // (x1,0,z0)
    const A=above(G,0.5,17.5,offset);const H=A[1];
    const P=atHeight(H,20.5,12.0,offset);                 // (xp0,H,z1p)
    const F=atHeight(H,45.0,24.0,offset);                 // (x1p,H,z1p)
    const zp0=P[2]-(32.5-20.5)/2;
    const T=above([P[0],0,zp0],32.5,0.5,offset);          // apex (xp0,H+hp,zp0)
    return {points:{G,D,Cg,A,P,F,T},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:H,xp0:P[0],z1p:P[2],x1p:F[0],zp0,hp:T[1]-H};
  },parts(g){const H=g.eaves;return [
    {kind:'cells',name:'walls',xs:[g.x0,g.xp0,g.x1p,g.x1],zs:[g.z0,g.zp0,g.z1p,g.z1],heights:[[H,H,H],[H,H+g.hp,H],[H,H,H]]},
  ];}},

  // Sprite 1492 (root 24), 30x28, offset -17/-5. A narrow house, 9.5 by 4.75:
  // left column 0 rows 7..18, bottom edges meet at (19.5,27.75), right column 29
  // rows 17..23. The left part is tall (eaves 11) under a hip roof whose ridge
  // runs along x from (9.5,0.5); the right part is a low flat wing (top 6) and a
  // chimney one unit square stands on the ridge at the junction, columns 20..23.
  24:{sprite:1492,steps:{low:0.5},read(offset){
    const G=onGround(0.5,18.5,offset);
    const D=inPlaneZ(G[2],0,19.5,27.75,offset);
    const Cg=inPlaneX(D[0],0,29.5,23.5,offset);
    const x0=G[0],z1=G[2],x1=D[0],z0=Cg[2],zm=(z0+z1)/2;
    const A=above(G,0.5,7.5,offset),eaves=A[1];
    const C=above(Cg,29.5,17.5,offset),low=C[1];
    const xr=inPlaneZ(zm,0,9.5,0.5,offset)[0];
    const R0=above([xr,0,zm],9.5,0.5,offset),ridge=R0[1];
    const xc=inPlaneZ(zm,0,21.75,0,offset)[0];
    const CT=above([xc,0,zm],21.75,3.0,offset);
    return {points:{G,D,Cg,A,C,R0,CT},x0,x1,z0,z1,zm,eaves,ridge,low,xm:xc,h0:Math.max(0,xr-x0),chimney:{x:xc,z:zm,size:1,top:CT[1]}};
  },parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.xm,g.x1],zs:[g.z0,g.z1],heights:[[{h:g.eaves,top:false},g.low]]},
    {kind:'gable',name:'roof',x0:g.x0,z0:g.z0,x1:g.xm,z1:g.z1,eaves:g.eaves,ridge:g.ridge,axis:'x',m:g.zm,h0:g.h0},
    // The chimney stands on the junction wall and reaches down to the wing's roof.
    {kind:'box',name:'chimney',x0:g.xm-g.chimney.size/2,y0:g.low,z0:g.zm-g.chimney.size/2,
      x1:g.xm+g.chimney.size/2,y1:g.chimney.top,z1:g.zm+g.chimney.size/2,bottom:true},
  ];}},
});

Object.assign(TRACES,{
  // Sprite 1567 (root 37), 36x28, offset -12/-9. L-footprint: two bottom prongs
  // (13.5,26.5) and (25.5,27.5) with the re-entrant corner at (18.5,23.75); left
  // column 0 rows 14..20, right column 35 rows 12..23. The back part is a tall
  // block under a gable along x (ridge 2:1 from (16.5,0.5) to (30.5,7.5), rake
  // 1:1 down to the right corner), the front-left part a lower wing (top row 14).
  // The grey projection at (13..16,0..4) is a chimney in front of the ridge.
  37:{sprite:1567,steps:{xa:0.25,xt:0.25,zb:0.25,wing:0.5},read(offset){
    const G=onGround(0.5,20.5,offset);                   // (x0,0,z1)
    const PA=inPlaneZ(G[2],0,13.5,26.5,offset);          // (xa,0,z1)  left prong
    const Cg=onGround(35.5,23.5,offset);                 // (x1,0,z0)
    const PB=inPlaneX(Cg[0],0,25.5,27.5,offset);         // (x1,0,zb)  right prong
    const x0=G[0],z1=G[2],x1=Cg[0],z0=Cg[2],xa=PA[0],zb=PB[2],zm=(z0+zb)/2;
    const W=above(G,0.5,14.0,offset),wing=W[1];
    const E=above(Cg,35.5,12.0,offset),eaves=E[1];
    const xt=inPlaneZ(zm,0,16.5,0.5,offset)[0];
    const R=above([xt,0,zm],16.5,0.5,offset),ridge=R[1];
    return {points:{G,PA,Cg,PB,W,E,R},x0,x1,z0,z1,xa,zb,xt,zm,wing,eaves,ridge};
  },parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.xt,g.xa,g.x1],zs:[g.z0,g.zb,g.z1],
      heights:[[g.wing,{h:g.eaves,top:false},{h:g.eaves,top:false}],[g.wing,g.wing,null]]},
    {kind:'gable',name:'roof',x0:g.xt,z0:g.z0,x1:g.x1,z1:g.zb,eaves:g.eaves,ridge:g.ridge,axis:'x',m:g.zm,cuts:[g.xa]},
    {kind:'box',name:'chimney',x0:g.xt-1.25,y0:g.wing-.5,z0:g.zm-.125,x1:g.xt-.25,y1:g.ridge+.25,z1:g.zm+.875,bottom:true},
  ];}},

  // Sprite 1432 (root 2), 35x37, offset -18/-15. A box under a mansard whose
  // flat top has its far corner at (19,0.5) and edges running 2:1 to (4,7) and
  // (30.5,5); the slopes climb 1:1 from the eave corners (rows 7..11 on the
  // left, 5..9 on the right). The near ground corner is not drawn (the sprite
  // stops at row 36), so the box is read from the side ground corners, like
  // FLATS 1. The drawing is not one solid: its right eave is four units above
  // its left, and the top is shifted toward the right corner. The trace keeps
  // the left eave and gives the top four insets: the hip widths say
  // ix0+iz1 = 1.75 and ix1+iz0 = 2, the top corner's column says ix0-iz0 = 1.5.
  2:{sprite:1432,steps:{ix0:0.25,iz0:0.25,ix1:0.25,iz1:0.25,top:0.5},read(offset){
    const G=onGround(0.5,29.5,offset);                   // (x0,0,z1)
    const Cg=onGround(34.5,31.5,offset);                 // (x1,0,z0)
    const A=above(G,0.5,11.5,offset),eaves=A[1];
    const x0=G[0],z1=G[2],x1=Cg[0],z0=Cg[2];
    const iz0=0.25,ix0=1.75,iz1=0,ix1=1.75;
    const T=above([x0+ix0,0,z0+iz0],19.0,0.5,offset);
    // The two prongs end separately at the bottom of the drawing; joining
    // them into one near corner filled the recess for the perpendicular wing.
    const xa=inPlaneZ(z1,0,15.5,36.5,offset)[0],zb=inPlaneX(x1,0,24.5,35.5,offset)[2];
    return {points:{G,Cg,A,T},x0,x1,z0,z1,xa,zb,eaves,ix0,iz0,ix1,iz1,top:T[1]};
  },parts(g){return [
    {kind:'l-mansard',name:'walls',...g,inset:1},
  ];}},
});

Object.assign(TRACES,{
  // LARGE OFFICE BLOCK, sprite 1442, 60x77, offset -30/-48. A full 15x15 box:
  // top corner (29.5,0.5), left and right top corners row 14.5, bottom corner
  // (29.5,76.5). Below row 51.5 the walls step back: the left edge moves from
  // column 0 to column 4 (two units in x), the right edge from 59 to 57 (one
  // unit in z); the near faces keep the full footprint. So the ground floor is
  // a smaller box under the upper storeys, which overhang it at the back.
  4:{sprite:1442,uvDensity:6,steps:{rx:0.25,rz:0.25,split:0.5},
    materialSwatch:{part:'portico-pier-',pixels:[
      [8,56],[9,56],[10,56],[11,56],[8,57],[9,57],[10,57],[11,57],
      [8,58],[9,58],[10,58],[11,58],[8,59],[9,59],[11,59],[12,59],
    ]},read(offset){
    const D=onGround(29.5,76.5,offset);                  // (x1,0,z1)
    const x1=D[0],z1=D[2];
    const x0=inPlaneZ(z1,0,0.5,14.5,offset)[0];
    const z0=inPlaneX(x1,0,59.5,14.5,offset)[2];
    const H=above([x0,0,z1],0.5,14.5,offset)[1];
    const split=above([x0,0,z1],0.5,51.5,offset)[1];
    const rx=(4.5-0.5)/2,rz=(59.5-57.5)/2;
    return {points:{D,L:[x0,H,z1],R:[x1,H,z0],S:[x0,split,z1]},x0,x1,z0,z1,eaves:H,split,rx,rz};
  },parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0+g.rx,g.x1],zs:[g.z0+g.rz,g.z1],heights:[[g.split]]},
    {kind:'cells',name:'upper',xs:[g.x0,g.x1],zs:[g.z0,g.z1],y0:g.split,heights:[[g.eaves]]},
    // Individual volumes seen inside the roof diamond; neither changes the
    // outer outline. Their hidden sides remain explicitly borrowed.
    {kind:'box',name:'roof-access',x0:g.x0+2.375,y0:g.eaves,z0:g.z0+5.875,
      x1:g.x0+6.125,y1:g.eaves+5,z1:g.z0+9.625,bottom:true},
    {kind:'box',name:'roof-vent',x0:g.x0+8,y0:g.eaves,z0:g.z0+4,x1:g.x0+10,y1:g.eaves+1.5,z1:g.z0+6,bottom:true},
    ...[0,1,2].map(i=>({kind:'box',name:'entrance-step-'+i,x0:g.x1-4+i*.35,y0:0,z0:g.z1-1.5+i*.35,x1:g.x1,y1:.5+i*.5,z1:g.z1,bottom:true})),
    ...[0,1,2].map(i=>({kind:'box',name:'portico-pier-'+i,x0:g.x0+.25,y0:0,z0:g.z0+2+i*5,x1:g.x0+1.25,y1:g.split,z1:g.z0+3+i*5,bottom:true})),
  ];}},
});

// Snow changes the pixels, not the measured office footprint or construction.
TRACES[5]={...TRACES[4],sprite:4569,climate:1};
TRACES[38]={...TRACES[37],sprite:4571,climate:1};

Object.assign(TRACES,{
  // 1553: the tall roof corners run from (33.5,0.5) to (6.5,13.5)
  // and (46.5,6.5). The lower side returns meet its full-length walls.
  31:{sprite:1553,steps:{u0:.25,u1:.25},read(offset){
    const left=onGround(.5,39.5,offset),right=onGround(53.5,39.5,offset);
    const u0=inPlaneZ(right[2],0,33.5,.5,offset)[0];
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],u0,u1:u0+6.5,
      eaves:21,back:above([u0,0,right[2]],33.5,.5,offset)[1]};
  },parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.u0,g.u1,g.x1],zs:[g.z0,g.z1],heights:[[g.eaves,{h:g.back-.75,top:false},g.eaves]]},
    {kind:'box',name:'roof',x0:g.u0,y0:g.back-.75,z0:g.z0,x1:g.u1,y1:g.back,z1:g.z1},
    {kind:'box',name:'canopy',x0:g.x0+.5,y0:7.5,z0:g.z1-.35,x1:g.u1-.75,y1:9.25,z1:g.z1+.25,bottom:true},
    {kind:'box',name:'sign',x0:g.u0+.5,y0:15,z0:g.z1-.15,x1:g.u0+2,y1:26.5,z1:g.z1+.2,bottom:true},
  ];}},
  // 4405: both street eaves are 21 pixels over their corresponding feet.
  39:{sprite:4405,read(offset){
    const left=onGround(.5,33.5,offset),right=onGround(48.5,33.5,offset);
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],eaves:above(left,.5,12.5,offset)[1]};
  },parts(g){return [
    {kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves-1,z1:g.z1,top:false,bottom:true},
    {kind:'box',name:'roof',x0:g.x0,y0:g.eaves-1,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1},
  ];}},
  // 4422 and 4423 have the same outline. The two ground prongs and the
  // sloping eave above each are visible in the original drawing.
  44:{sprite:4422,steps:{top:.5,xa:.25,zb:.25,ix0:.25,ix1:.25,iz0:.25,iz1:.25},read(offset){
    const left=onGround(.5,16.5,offset),right=onGround(37.5,18.5,offset);
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],
      xa:inPlaneZ(left[2],0,15.5,23.5,offset)[0],zb:inPlaneX(right[0],0,30.5,22.5,offset)[2],
      eaves:above(left,.5,10.5,offset)[1],top:10,ix0:.75,ix1:1,iz0:.75,iz1:1.25};
  },parts(g){return [
    {kind:'l-mansard',name:'walls',...g,inset:1},
    {kind:'box',name:'chimney',x0:g.x0+1.125,y0:5,z0:g.z0+3.75,x1:g.x0+2.125,y1:12.25,z1:g.z0+4.75,bottom:true},
  ];}},
});
TRACES[45]={...TRACES[44],sprite:4423,priorFinishedSprite:4422};

Object.assign(TRACES,{
  // Sprite 1478 (root 19), 65x76, offset -28/-47. Ground corners (1,60.5),
  // (32.5,75.5), (64.5,60.5): 15.75 square. The left corner's wall is 30 tall
  // (column 1 rows 30..60); from it the roof's x0 edge climbs 2:1 to the kink
  // (16.5,17): a shed roof rising 5.75 over 7.75 units of z. Above the kink
  // the back block's front face stands to its top edge, which runs 2:1 to the
  // apex (32.5,0.5) at the (x0,z0) corner: 44.75 tall. The drawing's right
  // corner is only 39.5 tall and its block front leans 4.5 px; the trace keeps
  // the apex and the vertical front, and the match says what that costs.
  19:{sprite:1478,uvDensity:6,groundContact:true,steps:{zk:0.25,hk:0.5,hb:0.5,eaves:0.5},
    reviewNote:'Obě křídla podle spritu 1478 používají stejný profil střechy s rovným vrchem a čtyřmi zkosenými boky. Každé má vlastní výšku a krytinu. Oplechování šedého křídla sleduje čelní zkosení.',
    surfaceDonors:{'red-roof-z0':'red-roof-z1','red-roof-x0':'red-roof-x1',
      'grey-roof-z0':'grey-roof-z1','grey-roof-x0':'grey-roof-x1'},
    facadeDonors:{'walls-z0-low':'walls-block-x1-low'},read(offset){
    const G=onGround(1.0,60.5,offset);
    const D=inPlaneZ(G[2],0,32.5,75.5,offset);
    const Cg=inPlaneX(D[0],0,64.5,60.5,offset);
    const x0=G[0],z1=G[2],x1=D[0],z0=Cg[2];
    const eaves=above(G,1.0,30.5,offset)[1];
    const zk=inPlaneX(x0,0,16.5,17.0,offset)[2];
    const hk=above([x0,0,zk],16.5,17.0,offset)[1];
    const hb=above([x0,0,z0],32.5,0.5,offset)[1];
    const right=above(Cg,64.5,21.0,offset)[1];
    return {points:{G,D,Cg,K:[x0,hk,zk],T:[x0,hb,z0]},x0,x1,z0,z1,zk,eaves,hk,hb,right};
  },parts(g){
    const roof=(name,z0,z1,y0,y1)=>({kind:'frustum',name,x0:g.x0,z0,x1:g.x1,z1,y0,
      X0:g.x0+.55,Z0:z0+.45,X1:g.x1-1.4,Z1:z1-2.25,y1});
    const crownBase=g.hk+.75;
    const grey=roof('grey-roof',g.zk,g.z1,g.eaves,g.hk);
    const bevel=g.z1-grey.Z1,oldSlope=(g.hk-g.eaves)/(g.z1-g.zk),slope=(g.hk-g.eaves)/bevel;
    // Keep the flashing registered to its line in sprite 1478 on the new face.
    const register=z=>g.z1-(g.z1-z)*(2+oldSlope)/(2+slope);
    const z0=register(10.4),z1=register(10.95),inset=(g.z1-z0)/bevel;
    const roofHeight=z=>g.eaves+slope*(g.z1-z);
    return [
      {kind:'shed',name:'walls',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.z1,zk:g.zk,hb:crownBase,hk:g.hk,hf:g.eaves,top:false,frontTop:false},
      roof('red-roof',g.z0,g.zk,crownBase,g.hb),grey,
      {...closedBox('roof-flashing',g.x0+.1+.55*inset,roofHeight(z1)-.2,z0,g.x1-.1-1.4*inset,roofHeight(z0)+.45,z1),
        topAt:(_x,z)=>roofHeight(z)+.45},
    ];
  }},
});

/* ------------------------------------------------- construction states */
// A state with its own sprite is its own solid, read the same way. The
// foundations are a ring of low walls around a floor, the frames a ring of
// bare walls open at the top; the window holes and rafter gaps the drawing
// leaves transparent are openings in the faces (closedMask), not geometry.
// The wall thickness is read from the top band at the left corner (its inner
// edge lies 4t pixels right of the outer one), the floor one unit under the
// wall top unless the drawing says otherwise; neither affects the silhouette,
// so snapping cannot check them. Posts and scaffold poles are not read.
/** Ring of walls (thickness t, height h) around a floor at `floor` (null = open). */
function warehouseBays(g,z0,z1,name,bottom=false){
  return [[g.x0,3.25,5.75],[5.75,8.25,g.x1]].map(([x0,m,x1],i)=>({
    kind:'gable',name:name+'-'+i,x0,z0,x1,z1,eaves:g.eaves,ridge:g.ridge,axis:'z',m,bottom,
  }));
}

function ring(name,x0,z0,x1,z1,t,h,floor,y0=0,back=h,tb=t,sides={}){
  // The far walls (x0 side, z0 side) may be lower and thinner than the near
  // ones: several foundation drawings show brick walls only at the front, a
  // kerb and posts behind; `sides` gives a wall its own height. A cell at the
  // part's base height is a flat sheet (a floor at ground level).
  const hz0=sides.z0??back,hx0=sides.x0??back,hx1=sides.x1??h,hz1=sides.z1??h,f=floor??y0;
  const H=(...v)=>Math.max(f,...v);
  const g={kind:'cells',name,y0,xs:[x0,x0+tb,x1-t,x1],zs:[z0,z0+tb,z1-t,z1],
    heights:[[H(hz0,hx0),H(hz0),H(hz0,hx1)],[H(hx0),floor,H(hx1)],[H(hx0,hz1),H(hz1),H(hx1,hz1)]]};
  // Flat cells next to each other merge into one sheet; a flat cell next to
  // a wall stays (its edges are the wall's foot).
  return g;
}
function flatsLRing(g){
  const {x0,x1,z0,z1,t}=g,xa=x1-(g.cutWidth??2),zb=z1-(g.cutDepth??2.5);
  const xs=[...new Set([x0,x0+t,xa-t,xa,x1-t,x1])].sort((a,b)=>a-b),zs=[...new Set([z0,z0+t,zb-t,zb,z1-t,z1])].sort((a,b)=>a-b);
  const heights=zs.slice(1).map((z,j)=>xs.slice(1).map((x,i)=>{
    const px=(x+xs[i])/2,pz=(z+zs[j])/2;
    if(px>=xa&&pz>=zb)return null;
    const wall=px<x0+t||px>x1-t||pz<z0+t||pz>z1-t||(px>=xa-t&&pz>=zb-t);
    if(!wall)return g.floor??null;
    return g.right!=null?(px>x1-t||pz<z0+t?g.right:g.eaves)
      :(px>x1-t||pz>z1-t||(px>=xa-t&&pz>=zb-t)?g.eaves:g.back);
  }));
  return {kind:'cells',name:'walls',xs,zs,heights};
}
export const STATE_TRACES={
  // TALL OFFICE BLOCK state 0, 64x37, offset -31/-6: brick walls at the front
  // (left column 0 rows 17..21, h 4), a floor at ground level with a kerb at
  // the back, scaffold poles read from the residual.
  1421:{sprite:1421,of:0,posts:true,uvDensity:6,samplePixelCells:true,steps:{t:0.25,back:0},read(offset){
    const G=onGround(0.5,21.5,offset),D=inPlaneZ(G[2],0,31.5,36.5,offset),Cg=inPlaneX(D[0],0,63.5,21.5,offset);
    const h=above(G,0.5,17.5,offset)[1];
    // Brick walls on the x0, z1 and x1 sides (the band from (0,17) up to
    // (24,8) is the x0 wall); the z0 side is grey floor with posts. The floor
    // lies at ground level; its near corner (31.5,31.5) five rows above the
    // near ground corner gives the front walls 2.5 thick.
    const F=atHeight(0,31.5,31.5,offset);
    return {points:{G,D,Cg,F},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,floor:0,back:0,t:+(D[0]-F[0]).toFixed(2)};
  },parts(g){
    const footing=ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,g.floor,0,g.back,g.t,{x0:g.eaves});
    // The red wall stops before the grey starter posts on the far side.
    footing.zs.splice(2,0,5.75);
    footing.heights[0][0]=g.floor;
    footing.heights.splice(1,0,[g.floor,g.floor,g.eaves]);
    return [footing,...postParts(g.posts)];
  }},
  // state 1: bare frame, same corners as 1423 (left column 0 rows 10..44,
  // ground row 53, bottom corner (32.5,68.5)); top band at the left corner
  // four pixels wide -> t 1. Open at the top.
  1422:{sprite:1422,of:0,uvDensity:6,samplePixelCells:true,read(offset){
    const G=onGround(0.5,53.0,offset),D=inPlaneZ(G[2],0,32.5,68.5,offset),Cg=inPlaneX(D[0],0,64.5,53.0,offset);
    const h=above(G,0.5,10.5,offset)[1];
    return {points:{G,D,Cg},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,t:1};
  },parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,null)];}},
  // root 2 state 0, 35x20, offset -18/2: low ring (h 3), floor corner 3.5 rows
  // above the ground corner: floor 2 -> t 0.75. Posts not read.
  1430:{sprite:1430,of:2,posts:true,read(offset){
    const G=onGround(0.5,12.5,offset),D=inPlaneZ(G[2],0,19.5,19.5,offset),Cg=inPlaneX(D[0],0,34.5,14.0,offset);
    const h=above(G,0.5,9.5,offset)[1],floor=h-1,I=atHeight(floor,19.5,16.0,offset);
    const back=above([G[0],0,Cg[2]],15.5,3.0,offset)[1];      // far corner top, row 3
    return {points:{G,D,Cg,I},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,floor,back,t:+(D[0]-I[0]).toFixed(2)};
  },parts(g){return [flatsLRing(g),...postParts(g.posts)];}},
  // root 2 state 1, 35x35, offset -18/-13: frame with the 1432 corners (left
  // column 0 rows 9..27, right column 34 rows 7..29, near corner clipped);
  // top band three pixels -> t 0.75.
  // The drawing's left wall is 18 tall, its right wall 22; the height is read
  // where the two top edges meet, the far corner (19.5,0.5): 19.5.
  // Third reading: each wall with the height its own corner shows — left
  // corner row 9.5 for the x0 and z1 walls (18), right corner row 7.5 for the
  // x1 and z0 walls (22); the far corner cell takes the taller.
  1431:{sprite:1431,of:2,steps:{right:0.5},read(offset){
    const G=onGround(0.5,27.5,offset),Cg=onGround(34.5,29.5,offset);
    const h=above(G,0.5,9.5,offset)[1],right=above(Cg,34.5,7.5,offset)[1];
    return {points:{G,Cg},x0:G[0],x1:Cg[0],z0:Cg[2],z1:G[2],eaves:h,right,t:0.75};
  },parts(g){return [flatsLRing(g)];}},
  // LARGE OFFICE BLOCK state 0: broad piers at the four corners and side
  // midpoints. The corner and midpoint piers overlap in the source drawing.
  1440:{sprite:1440,of:4,uvDensity:6,samplePixelCells:true,read:()=>({}),parts(){
    // Fit each pier to the raw silhouette: corner ones are wider, and the
    // middle pier on the left is lower. Preserve the gaps in plan.
    return [
      [1.875,.875,6.125,5.625,11],
      [10.125,.875,14.625,5.625,11],
      [1.875,10.125,6.375,14.625,11],
      [10.375,9.875,14.625,14.625,11.5],
      [6.375,2.125,10,4.625,10.5],
      [6.5,10.875,10.125,13.625,11],
      [3.875,5.875,5.625,10,8.25],
      [10.875,5.875,13.625,9.625,11],
    ].map(([x0,z0,x1,z1,y1],i)=>({kind:'box',name:'pillar'+i,x0,y0:0,z0,x1,y1,z1,bottom:true}));
  }},
  // state 1, 60x77, offset -30/-48: the frame has the 1442 outline exactly,
  // recessed ground floor included; the upper storeys are a ring (t 1) open
  // at the top over the solid ground floor.
  1441:{sprite:1441,of:4,uvDensity:6,samplePixelCells:true,steps:{rx:0.25,rz:0.25,split:0.5},read(offset){
    const D=onGround(29.5,76.5,offset),x1=D[0],z1=D[2];
    const x0=inPlaneZ(z1,0,0.5,14.5,offset)[0],z0=inPlaneX(x1,0,59.5,14.5,offset)[2];
    const H=above([x0,0,z1],0.5,14.5,offset)[1],split=above([x0,0,z1],0.5,51.5,offset)[1];
    return {points:{D},x0,x1,z0,z1,eaves:H,split,rx:2,rz:1,t:1};
  },parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0+g.rx,g.x1],zs:[g.z0+g.rz,g.z1],heights:[[g.split]]},
    ring('upper',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,null,g.split),
    closedBox('front-frame-pier',6.875,g.split,g.z1-2.5,9.375,g.eaves,g.z1-.65),
  ];}},
  // TOWN HOUSES 1 state 0, 26x16, offset -14/8: a low ring (left column 0
  // rows 4..8, h 2) with a floor; floor corner (13,12.5) three rows above the
  // ground corner (13.5,15.5): floor 1 -> t 1.
  1444:{sprite:1444,of:6,posts:true,read(offset){
    const G=onGround(0.5,8.5,offset),D=inPlaneZ(G[2],0,13.5,15.5,offset),Cg=inPlaneX(D[0],0,25.5,11.5,offset);
    const h=above(G,0.5,4.5,offset)[1],floor=1,I=atHeight(floor,13.5,12.5,offset);
    // The far corner is drawn at row 3, i.e. at ground level: far walls none.
    return {points:{G,D,Cg,I},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,floor,back:floor,t:+Math.max(0.5,D[0]-I[0]).toFixed(2)};
  },parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,g.floor,0,g.back),...postParts(g.posts)];}},
  // state 1, 26x27, offset -14/-3: the house of 1446 with the roof lower and
  // its planes open between the rafters; read like root 6, plus the end slab.
  1445:{sprite:1445,of:6,read(offset){
    const D=onGround(15.5,26.5,offset),G=inPlaneZ(D[2],0,0.5,19.5,offset),A=above(G,0.5,7.5,offset),eaves=A[1];
    const C=inPlaneX(D[0],eaves,25.5,12.0,offset),z0=C[2],z1=D[2],x0=G[0],x1=D[0],zm=(z0+z1)/2;
    // The ridge starts 0.6 unit outside the x0 wall: the bare rafters
    // overhang the gable end, so h0 may be negative here. The drawing's roof
    // top is not one line (1:1 from the tip (4,0) to (8,4), flat 13..20 on
    // row 6..7, the x1 rake from (20,7)): bare rafters. Four readings — tip,
    // ridge body one row lower, tip plus a gable-end slab (0.935) — do not
    // beat this one; 0.945 stays and is below the bar.
    const [sx,sy]=toScreen(4.5,0.5,offset),xr=sx/2+zm,ridge=xr+zm-sy;
    return {points:{D,G,A,C,R0:[xr,ridge,zm]},x0,x1,z0,z1,eaves,ridge,zm,h0:xr-x0};
  },parts(g){return [
    {kind:'box',name:'walls',x0:g.x0,y0:0,z0:g.z0,x1:g.x1,y1:g.eaves,z1:g.z1,top:false,bottom:true},
    {kind:'gable',name:'roof',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.z1,eaves:g.eaves,ridge:g.ridge,axis:'x',m:g.zm,h0:g.h0},
  ];}},
  // OFFICE BLOCK 2 state 0, 52x31, offset -25/-3: a ring of brick walls with
  // bare ground inside; the transparent interior is ground, not an opening,
  // so the match is measured against the raw mask.
  // Read as a ring six units tall (left column 0 rows 12..18) with the inner
  // top corner at (25.5,23): 6 + 2t = 7.5 -> t 0.75. The drawing mixes brick
  // walls, posts and flat dirt bands (grey and white, rows 13..19 at both
  // sides and in front) that no solid of this vocabulary can be; a reading as
  // a two-unit ring at rows 11..13 was worse (0.29). The match stays at 0.63
  // and says so; third attempt, left here.
  1458:{sprite:1458,of:13,posts:true,read(offset){
    const G=onGround(0.5,18.5,offset),D=inPlaneZ(G[2],0,25.5,30.5,offset),Cg=inPlaneX(D[0],0,51.5,18.5,offset);
    const h=above(G,0.5,12.5,offset)[1],I=atHeight(h,25.5,23.0,offset);
    return {points:{G,D,Cg,I},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,t:+Math.max(0.5,D[0]-I[0]).toFixed(2)};
  },holes:'ground',parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,null),...postParts(g.posts)];}},
  // state 1, 52x61, offset -25/-33: frame with the 1460 corners; top band two
  // pixels -> t 0.5.
  1459:{sprite:1459,of:13,read(offset){
    const D=onGround(26,60.5,offset),G=inPlaneZ(D[2],0,0.5,48.5,offset),A=above(G,0.5,12.5,offset),h=A[1];
    const C=inPlaneX(D[0],h,51.5,12.5,offset);
    return {points:{D,G,A,C},x0:G[0],x1:D[0],z0:C[2],z1:D[2],eaves:h,t:0.5};
  },parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,null)];}},
  // WAREHOUSE 1 state 0, 48x29, offset -23/-5: low ring (left column 0 rows
  // 11..18, h 7 on the left, the drawing's right wall is lower), floor corner
  // (21.5,22) six rows above the ground corner (21.5,28.5): floor 5 -> t 0.5.
  1473:{sprite:1473,of:18,posts:true,uvDensity:4,samplePixelCells:true,read(offset){
    const G=onGround(0.5,18.5,offset),D=inPlaneZ(G[2],0,21.5,28.5,offset),Cg=inPlaneX(D[0],0,47.5,16.5,offset);
    const h=above(G,0.5,11.5,offset)[1],floor=h-2,I=atHeight(floor,21.5,22.0,offset);
    const back=above([G[0],0,Cg[2]],26.5,1.0,offset)[1];      // far corner top, row 1
    return {points:{G,D,Cg,I},x0:G[0],x1:D[0],z0:Cg[2],z1:G[2],eaves:h,floor,back,t:+Math.max(0.5,D[0]-I[0]).toFixed(2)};
  },parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,g.floor,0,g.back),...postParts(g.posts)];}},
  // State 1 keeps both end frames but has open bays where the roofing goes.
  1474:{sprite:1474,of:18,uvDensity:6,samplePixelCells:true,read(offset){
    const D=onGround(22,42.5,offset),G=inPlaneZ(D[2],0,0.5,32.5,offset),A=above(G,0.5,12.5,offset),h=A[1];
    return {x0:G[0],x1:D[0],z0:-.625,z1:D[2],eaves:h-1,ridge:20.75,t:1.25};
  },parts(g){return [
    ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,null),
    ...warehouseBays(g,g.z0,g.z0+g.t,'frame-back',true),
    ...warehouseBays(g,g.z1-g.t,g.z1,'frame-front',true),
  ];}},
  // FLATS 1 state 1, 40x38, offset -19/-18: frame with the 1523 corners (near
  // corner not drawn); top band two pixels -> t 0.5.
  1521:{sprite:1521,of:27,read(offset){
    const G=onGround(0.5,33.5,offset),Cg=onGround(39.5,33.5,offset),A=above(G,0.5,9.5,offset);
    return {points:{G,Cg,A},x0:G[0],x1:Cg[0],z0:Cg[2],z1:G[2],eaves:A[1],back:A[1],t:0.5,cutDepth:2};
  },parts(g){return [flatsLRing(g)];}},
};

Object.assign(STATE_TRACES,{
  // Root 19 state 0, sprite 1476, 64x37, offset -27/-8: the same drawing type
  // as 1421: a low open foundation with posts along the rear edge. Sample
  // pixel centres so a narrow concrete face does not pick up adjacent bricks.
  1476:{sprite:1476,of:19,posts:true,uvDensity:6,samplePixelCells:true,steps:{z0:0,back:0},read(){
    return {x0:.125,x1:15.875,z0:-2.125,z1:13.375,eaves:5,floor:.75,back:0,t:.5};
  },parts(g){return [ring('walls',g.x0,g.z0,g.x1,g.z1,g.t,g.eaves,g.floor,0,g.back,g.t,{x0:g.eaves}),...postParts(g.posts)];}},
  // Root 19 state 1, sprite 1477, 65x69, offset -28/-40: the bare frame of
  // 1478 before its shed roof: a front ring 29 tall (left column 1 rows
  // 24..53) and, behind the kink (17,17), the back block's ring up to the
  // apex (32.5,0.5): 44.75, both one unit thick and open at the top. The
  // drawing's right corner is 38.5 tall, as in 1478. One cell grid so the
  // dividing wall at the kink is shared, not doubled.
  1477:{sprite:1477,of:19,uvDensity:6,samplePixelCells:true,steps:{zk:0.25,hb:0.5,eaves:0.5},
    facadeDonors:{
      'walls-0-0-z0-0':'walls-0-2-x1-0',
      'walls-0-1-z0-0':'walls-1-2-x1-0',
      'walls-0-2-z0-0':'walls-0-2-x1-0',
      'walls-2-1-z0-0':'walls-1-2-x1-0',
    },read(offset){
    const G=onGround(1.0,53.5,offset),D=inPlaneZ(G[2],0,32.5,68.5,offset),Cg=inPlaneX(D[0],0,64.5,53.5,offset);
    const x0=G[0],z1=G[2],x1=D[0],z0=Cg[2];
    const eaves=above(G,1.0,24.5,offset)[1];
    const zk=inPlaneX(x0,0,17.0,17.0,offset)[2];
    const hb=above([x0,0,z0],32.5,0.5,offset)[1];
    const right=above(Cg,64.5,15.0,offset)[1];
    return {points:{G,D,Cg,K:[x0,eaves,zk],T:[x0,hb,z0]},x0,x1,z0,z1,zk,eaves,hb,right,t:1};
  },parts(g){const t=g.t,H=g.hb,h=g.eaves;return [
    {kind:'cells',name:'walls',...g,hk:h,setback:2.25,xs:[g.x0,g.x0+t,g.x1-t,g.x1],zs:[g.z0,g.z0+t,g.zk-t/2,g.zk+t/2,g.z1-t,g.z1],
      heights:[[H,H,H],[H,null,H],[H,H,H],[h,null,h],[h,h,h]]},
  ];}},
});

// Read the low foundation and the taller roof frame independently. The bare
// frame has an open top and a visible post at the left peak, (4.5,3.5).
function smallFlatsFrame(sprite,eaves,top){
  return {sprite,of:44,steps:{top:.5,xa:.25,zb:.25,ix0:.25,ix1:.25,iz0:.25,iz1:.25},read(offset){
    const left=onGround(.5,sprite===4420?9.5:14.5,offset);
    return {x0:left[0],x1:12.625,z0:3.375,z1:left[2],xa:9.875,zb:6.875,eaves,top,ix0:0,ix1:2.75,iz0:2,iz1:1.25};
  },parts(g){
    const frame=sprite===4421;
    return [{kind:'l-mansard',name:'walls',...g,inset:1,openTop:frame},
      ...(frame?[{kind:'box',name:'frame-post',x0:2.125,x1:2.875,z0:8.375,z1:9.125,y0:g.eaves-.5,y1:9.5,bottom:true}]:[])];
  }};
}
STATE_TRACES[4420]=smallFlatsFrame(4420,2.75,5.25);
STATE_TRACES[4421]=smallFlatsFrame(4421,5.25,9);
STATE_TRACES[4422]={...TRACES[44],of:45};

/* Arctic house families, with their original sprite registration. */
const arctic=(sprite,trace)=>({...trace,sprite,climate:1});
const closedBox=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});
function roofedBlock(name,x0,z0,x1,z1,eaves,ridge,axis,m,h0=0){
  return [
    {...closedBox(`walls-${name}`,x0,0,z0,x1,eaves,z1),top:false},
    {kind:'gable',name:`roof-${name}`,x0,z0,x1,z1,eaves,ridge,axis,m,h0},
  ];
}

TRACES[46]=arctic(4426,TRACES[44]);
TRACES[47]={...arctic(4427,TRACES[46]),priorFinishedSprite:4426};
TRACES[48]=arctic(4432,{
  steps:TRACES[44].steps,
  read(offset){
    const left=onGround(.5,18.5,offset),right=onGround(35.5,20.5,offset);
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],
      xa:inPlaneZ(left[2],0,10.5,22.5,offset)[0],zb:inPlaneX(right[0],0,25.5,24.5,offset)[2],
      eaves:above(left,.5,10.5,offset)[1],top:11.5,ix0:1.25,ix1:1.5,iz0:.75,iz1:1.25};
  },
  parts(g){return [
    {kind:'l-mansard',name:'walls',...g,inset:1},
    closedBox('chimney',g.x0+3,6,g.z0+1.25,g.x0+4,13.25,g.z0+2.25),
  ];},
});
TRACES[49]={...arctic(4433,TRACES[48]),priorFinishedSprite:4432};

TRACES[50]=arctic(4437,{
  steps:{low:.5,split:.25},
  read(offset){
    const left=onGround(.5,77.5,offset),right=onGround(55.5,80.5,offset);
    const split=left[2]-1;
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],split,
      eaves:above([left[0],0,split],2.5,11.5,offset)[1],low:above(left,.5,47.5,offset)[1]};
  },
  parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.x1],zs:[g.z0,g.split,g.z1],heights:[[g.eaves],[g.low]]},
    closedBox('roof-vent',3.25,g.eaves-.1,4.75,5.5,g.eaves+2.25,7),
  ];},
});
TRACES[51]=arctic(4574,TRACES[50]);

TRACES[52]=arctic(4441,{
  steps:{u0:.25,u1:.25,split:.25,low:.5,annex:.5},
  read(offset){
    const right=onGround(51.5,79.5,offset),left=onGround(1.5,80.5,offset);
    const split=inPlaneX(left[0],0,8.5,14.5,offset)[2];
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],split,u0:6,u1:8.25,
      eaves:above([left[0],0,split],8.5,14.5,offset)[1],low:33.5,annex:39};
  },
  parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.u0,g.u1,g.x1],zs:[g.z0,g.split,g.z1],
      heights:[[g.eaves,g.eaves,g.eaves],[g.low,null,g.annex]]},
    closedBox('roof-plant',5,g.eaves-.1,4,7.25,g.eaves+10.25,6.5),
  ];},
});
TRACES[53]={...arctic(4575,TRACES[52]),geometrySprite:4441};

TRACES[54]=arctic(4445,{
  steps:{u0:.25,u1:.25,v0:.25,v1:.25,upper:.5},
  read(offset){
    const left=onGround(1.5,102.5,offset),right=onGround(50.5,102.5,offset);
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],
      eaves:above(left,1.5,33.5,offset)[1],u0:2.25,u1:9.25,v0:4.25,v1:11.5,upper:94};
  },
  parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.u0,g.u1,g.x1],zs:[g.z0,g.v0,g.v1,g.z1],
      heights:[[g.eaves,g.eaves,g.eaves],[g.eaves,g.upper,g.eaves],[g.eaves,g.eaves,g.eaves]]},
    closedBox('cornice',g.x0-.25,g.eaves-13,g.z0-.25,g.x1+.25,g.eaves-10,g.z1+.25),
    closedBox('roof-plant',g.x1-2,g.eaves-.15,g.z0+.15,g.x1-.25,g.eaves+7,g.z0+1.5),
    closedBox('entrance',9,.05,12,14.25,3.5,15.25),
    closedBox('entry-steps',13.1,0,13.6,15.1,1.75,15.05),
    closedBox('planter-east',13.75,0,.75,14.5,8.25,2),
  ];},
});
TRACES[55]={...arctic(4576,TRACES[54]),geometrySprite:4445,uvDensity:6,
  constructionSampling:{uvDensity:6,samplePixelCells:true},
  parts(g){
    const x0=g.x1-2.125,x1=g.x1-.125;
    const vents=[9.5,6.5,3.5].map((z,i)=>({
      ...closedBox('terrace-vent-'+i,x0,g.eaves-.125,z-.625,x1,g.eaves+4.5,z+.625),
      topAt:x=>g.eaves+1.5+3*(x-x0)/(x1-x0),
    }));
    return [
      ...TRACES[54].parts(g).filter(part=>part.name!=='roof-plant'),
      ...vents,
      closedBox('penthouse-vent-0',4.125,g.upper-.125,5.375,5.375,g.upper+3,6.625),
      closedBox('penthouse-vent-1',3.875,g.upper-.125,7.5,4.875,g.upper+1.75,8.625),
      // The white diagonal at rows 96–105 is the top of the entrance canopy.
      closedBox('entry-canopy',g.x1-.125,8.5,4.25,g.x1+2.375,10.25,13.5),
      // The dark green vertical feature in 4445 is a tree beside the steps.
      closedBox('entry-tree-trunk',14.7,1.5,14.45,15.05,3.5,14.8),
      closedBox('entry-tree-crown',14.25,3.25,14,15.5,9.75,15.25),
    ];
  }};

TRACES[56]=arctic(4450,{
  steps:{split:.25,low:.5},
  read(offset){
    const left=onGround(.5,23.5,offset),right=onGround(29.5,18.5,offset);
    const xm=(left[0]+right[0])/2,split=9.125;
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],xm,split,
      eaves:above(right,29.5,7.5,offset)[1],ridge:above([xm,0,right[2]+1.25],21.5,.5,offset)[1],low:5};
  },
  parts(g){return [
    ...roofedBlock('main',g.x0,g.z0,g.x1,g.split,g.eaves,g.ridge,'z',g.xm,1.25),
    closedBox('wing',g.x0,0,g.split,g.x1,g.low,g.z1),
    closedBox('chimney',g.xm-.6,g.low-.1,g.split-.15,g.xm+.6,g.ridge+.6,g.split+1.05),
  ];},
});
TRACES[57]={...arctic(4451,TRACES[56]),priorFinishedSprite:4450};

TRACES[58]=arctic(4461,{
  steps:{split:.25,front:.5,frontRidge:.25},
  read(offset){
    const left=onGround(1.5,52.5,offset),right=onGround(64.5,52.5,offset);
    const backRidge=inPlaneX(left[0],0,25.5,.5,offset)[2],split=2*backRidge-right[2];
    const frontRidge=inPlaneX(left[0],0,9.5,17.5,offset)[2];
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],split,backRidge,frontRidge,
      eaves:above(right,64.5,25.5,offset)[1],ridge:above([left[0],0,backRidge],25.5,.5,offset)[1],
      front:above(left,1.5,31.5,offset)[1],frontTop:above([left[0],0,frontRidge],9.5,17.5,offset)[1]};
  },
  parts(g){return [
    {kind:'cells',name:'walls',xs:[g.x0,g.x1],zs:[g.z0,g.split,g.z1],
      heights:[[{h:g.eaves,top:false}],[{h:g.front,top:false}]]},
    {kind:'gable',name:'roof-rear',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.split,eaves:g.eaves,ridge:g.ridge,axis:'x',m:g.backRidge},
    {kind:'gable',name:'roof-front',x0:g.x0,z0:g.split,x1:g.x1,z1:g.z1,eaves:g.front,ridge:g.frontTop,axis:'x',m:g.frontRidge},
  ];},
});
TRACES[59]=arctic(4578,TRACES[58]);

TRACES[60]=arctic(4465,{
  steps:{split:.25,wide:.25,rearRidge:.5},
  read(offset){
    const left=onGround(.5,29.5,offset),right=onGround(52.5,33.5,offset),front=onGround(21.5,48.5,offset);
    const zm=inPlaneX(front[0],0,40.5,6.5,offset)[2],split=inPlaneZ(zm,0,28.5,1.5,offset)[0];
    const narrowRidge=inPlaneX(left[0],0,12.5,.5,offset)[2];
    return {x0:left[0],x1:front[0],z0:right[2],z1:front[2],wide:left[2],split,zm,narrowRidge,
      eaves:above(left,.5,15.5,offset)[1],ridge:above([split,0,zm],28.5,1.5,offset)[1],
      rearRidge:above([left[0],0,narrowRidge],12.5,.5,offset)[1]};
  },
  parts(g){return [
    ...roofedBlock('nave',g.x0,g.z0,g.split,g.wide,g.eaves,g.rearRidge,'x',g.narrowRidge),
    ...roofedBlock('entrance',g.split,g.z0,g.x1,g.z1,g.eaves,g.ridge,'x',g.zm),
    closedBox('church-steps',g.x1-.1,0,g.zm-4,g.x1+.9,2.5,g.zm+3),
  ];},
});

// Snow changes the recorded offset and outline, so register this church separately.
TRACES[61]=arctic(4579,TRACES[60]);

// The third Arctic cottage has the same recessed L footprint through all
// three drawings, but its roof and the masonry rise separately.
function arcticCottage(sprite,foot,eaves,top,openTop=false){
  return arctic(sprite,{of:62,steps:{xa:.25,zb:.25,top:.5,ix0:.25,ix1:.25,iz0:.25,iz1:.25},
    read(offset){
      const left=onGround(.5,foot,offset),right=onGround(35.5,foot-2,offset);
      return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],xa:left[0]+4.75,zb:right[2]+5.5,
        eaves,top,ix0:1.25,ix1:1.75,iz0:.75,iz1:1.25};
    },
    parts(g){return [{kind:'l-mansard',name:'cottage',...g,inset:1,openTop}];},
  });
}
TRACES[62]=arcticCottage(4469,20.5,6,12.5);
TRACES[63]={...arctic(4581,TRACES[62]),priorFinishedSprite:4469};
STATE_TRACES[4467]=arcticCottage(4467,13.5,1.5,4.25);
STATE_TRACES[4468]=arcticCottage(4468,17.5,4.75,9.5,true);
STATE_TRACES[4469]=TRACES[62];

TRACES[64]=arctic(4470,{
  uvDensity:6,
  // This slope overlaps wall and terrace pixels in the source projection.
  mirroredRoofSlopes:['roof-shop-roof-z0'],
  terracePaving:{minimum:80,pixels:[
    [49,22],[50,22],[51,22],[52,22],[49,23],[50,23],[51,23],[52,23],
    [49,24],[50,24],[51,24],[52,24],[49,25],[50,25],[51,25],[52,25],
  ]},
  facadeDonors:{'roof-shop-end-x0':'roof-shop-end-x1','terrace-z0':'walls-shop-z1'},
  read(offset){
    const left=onGround(1.5,44.5,offset),right=onGround(64.5,44.5,offset);
    const z0=right[2],z1=left[2],x0=left[0],x1=right[0],zm=z0+11.25;
    return {x0,x1,z0,z1,eaves:22,ridge:above([x0,0,zm],9.5,.5,offset)[1],zm,back:22.5};
  },
  parts(g){
    // The back parapet runs the whole width. The terrace sits behind the
    // pitched front wing, whose eaves are equally far from the ridge.
    const split=2*g.zm-g.z1,paving=g.back-1.5,edge=.625;
    const dormerFront=g.z1-1.625;
    const dormerBase=g.eaves+(g.ridge-g.eaves)*1.625/(g.z1-g.zm)-.25;
    return [
      ...roofedBlock('shop',g.x0,split,g.x1,g.z1,g.eaves,g.ridge,'x',g.zm),
      // Snow exposes two brick triangles with the same base and ridge levels.
      ...[[g.x0+2.625,1.5],[g.x0+10.25,.75]].map(([m,half],i)=>({
        kind:'gable',name:'dormer-'+i,x0:m-half,x1:m+half,z0:dormerFront-1.125,z1:dormerFront,
        eaves:dormerBase,ridge:dormerBase+3.5,axis:'z',m,bottom:true,
      })),
      closedBox('terrace',g.x0,0,g.z0,g.x1,paving,split),
      closedBox('terrace-parapet-x0',g.x0,paving,g.z0+edge,g.x0+edge,g.back,split),
      closedBox('terrace-parapet-x1',g.x1-edge,paving,g.z0+edge,g.x1,g.back,split),
      closedBox('terrace-parapet-z0',g.x0,paving,g.z0,g.x1,g.back,g.z0+edge),
    ];
  },
});
TRACES[65]=arctic(4582,{...TRACES[64],terracePaving:{...TRACES[64].terracePaving,minimum:130}});

function hotelWing(name,{xs,z0,z1,m,eaves,ridge,crossX,crossRidge,crossEnd}){
  const x0=xs[0],x1=xs.at(-1);
  return [
    {kind:'cells',name:'walls-'+name,xs,zs:[z0,z1],heights:[xs.slice(1).map(()=>({h:eaves,top:false}))]},
    {kind:'gable',name:'roof-'+name,x0,z0,x1,z1,eaves,ridge,axis:'x',m,cuts:xs.slice(1,-1)},
    // The second peak in the source is a transverse roof projecting behind
    // this wing. Its inner hip runs into the long roof.
    {kind:'gable',name:'roof-'+name+'-cross',x0:crossX-4.25,z0:z0-1,x1:crossX+4.25,z1:crossEnd,
      eaves,ridge:crossRidge,axis:'z',m:crossX,h1:1.5,bottom:true},
  ];
}
function hotel(sprite,pairedSprite){
  const crossRoofs=['west','east'].map(wing=>[`roof-${wing}-cross-roof-x0`,`roof-${wing}-cross-roof-x1`]);
  return arctic(sprite,{pairedSprite,terrain:true,uvDensity:6,groundPixelCells:true,
    reviewNote:`Pohled 180° přebírá fasády a štíty z pohledu 0° ve spritech ${sprite} a ${pairedSprite}. Výřez oken na užším čele vyššího křídla navazuje na sousední fasádu ve stejné výšce. Zadní sklony kopírují krytinu protějšího sklonu a v zakrytých místech používají vzorek původní krytiny.`,
    // The short end cell is clean in the source view and has its own edge pixels.
    roofTextureDonors:[...crossRoofs,...[1,2,3].map(i=>[`roof-east-roof-z0-${i}`,`roof-east-roof-z1-${i}`])],
    borrowedRoofSwatch:Array.from({length:16},(_,i)=>[23+i%4,9+Math.floor(i/4)]),
    rearSeam:['walls-west-0-0-x0','walls-west-0-0-z0'],
    mirroredDonors:{
      ...Object.fromEntries(crossRoofs),
      ...Object.fromEntries([['west',5],['east',4]].flatMap(([wing,count])=>Array.from({length:count},(_,i)=>[
        `walls-${wing}-0-${i}-z0`,`walls-${wing}-0-${i}-z1`,
      ]))),
      'walls-west-0-0-x0':[1,2,3].map(i=>`walls-west-0-${i}-z1`),
      'walls-east-0-0-x0':'walls-east-0-3-x1',
      'roof-west-end-x0':'roof-west-end-x1',
      'roof-east-end-x0':'roof-east-end-x1',
      'roof-west-cross-end-z0':'roof-west-cross-end-z1',
      'roof-east-cross-end-z0':'roof-east-cross-end-z1',
    },
    // Visible paving along the first sprite's tile boundary, also in snow.
    groundPaving:[[2,26],[3,26],[4,27],[5,27],[6,28],[7,28],[8,29],[9,29],
      [10,30],[11,30],[12,31],[13,31],[14,32],[2,27],[5,28],[8,30]],
    read:()=>({}),
    parts(){return [
        ...hotelWing('west',{xs:[3.375,6.25,8.75,11.75,13.75,15.25],z0:9,z1:15,m:9.75,eaves:21,ridge:25.75,
          crossX:10.25,crossRidge:31,crossEnd:12.75}),
        ...hotelWing('east',{xs:[15.25,17.125,23.125,28.125,30.75],z0:2.5,z1:14.25,m:6.625,eaves:20.75,ridge:25.75,
          crossX:24.75,crossRidge:29.5,crossEnd:7.625}),
    ];},
  });
}
TRACES[66]=TRACES[67]=hotel(4475,4476);
TRACES[68]=TRACES[69]=hotel(4583,4584);
STATE_TRACES[4473]=arctic(4473,{
  pairedSprite:4474,of:66,terrain:true,uvDensity:6,samplePixelCells:true,groundPixelCells:true,read:()=>({}),
  scaffold:[
    {columns:[0,39],footprint:[.5,4.5,17,12.5],returnRow:17},
    {columns:[39,82],footprint:[16,2.5,32,13.5],returnRow:29},
  ],
  parts:()=>[closedBox('platform-west',4,0,5.25,15.5,3,12),closedBox('platform-east',16,0,2.75,29.5,3.75,12.75)],
});

function footprint(offset,left,right){
  const a=onGround(...left,offset),b=onGround(...right,offset);
  return {x0:a[0],x1:b[0],z0:b[2],z1:a[2]};
}
function walls(g,name='walls',height=g.eaves){
  return closedBox(name,g.x0,0,g.z0,g.x1,height,g.z1);
}
function arcticOffice(sprite,frame=false){
  return arctic(sprite,{of:70,steps:{split:.25,wing:.5,hip:.25},...(!frame?{uvDensity:6}:{}),
    read(offset){
      const g=footprint(offset,[.5,55.5-(frame?2:0)],[64.5,55.5-(frame?2:0)]);
      return {...g,split:g.x0+7.75,eaves:frame?38:40.5,wing:frame?29:30.5,ridge:frame?34:35.5,hip:1.5};
    },
    parts(g){
      const rear={kind:'cells',name:'brick-block',xs:[g.x0,g.split],zs:[g.z0,g.z1],
        heights:[[g.eaves]]};
      const front={kind:'cells',name:'stone-wing',xs:[g.split,g.x1],zs:[g.z0,g.z1],
        heights:[[{h:g.wing,top:false}]]};
      return frame?[openFrame(rear),front]:[rear,front,
        {kind:'frustum',name:'roof-stone-wing',x0:g.split,z0:g.z0,x1:g.x1,z1:g.z1,
          y0:g.wing,X0:g.split,Z0:g.z0,X1:g.x1-2.5,Z1:g.z1,y1:g.ridge}];
    },
  });
}
TRACES[70]=arcticOffice(4479);
// The stone wing hides most of the brick block's opposite wall.
TRACES[70].facadeDonors={'brick-block-0-0-x0':'brick-block-0-0-z1'};
TRACES[71]=arctic(4577,TRACES[70]);
STATE_TRACES[4478]=arcticOffice(4478,true);
STATE_TRACES[4477]=platformWithPosts(4477,70,offset=>({
  ...footprint(offset,[.5,21.5],[63.5,21.5]),eaves:4,
}),[[44,7,11,1.5],[49,9,14,1.5],[55,12,17,1.5],[61,15,21,1.5]]);

TRACES[72]=arctic(4484,{
  read(offset){
    const [originX,,originZ]=onGround(16.5,60.125,offset);
    return {originX,originZ,width:31,depth:16.25,height:60.5};
  },
  parts({originX,originZ,width,depth,height}){
    // These orthogonal axes project to (+8,+2) and (-4,+4) in the drawing.
    const prism=(name,u0,u1,v0,v1,y0,y1)=>({
      kind:'loft',name,
      rings:[y0,y1].map(y=>[[u0,v0],[u1,v0],[u1,v1],[u0,v1]].map(([u,v])=>
        [originX+3*u/8+v/4,y,originZ-u/8+3*v/4])),
    });
    const plinth=2,innerDepth=depth-1.25;
    return [
      prism('tower',0,width,0,depth,plinth,height),
      prism('recessed-base',0,width,0,innerDepth,0,plinth),
      ...[[0,4.5],[9,18],[23.375,width]].map(([u0,u1],i)=>
        prism('entrance-pier-'+i,u0,u1,innerDepth,depth,0,plinth)),
    ];
  },
});
TRACES[73]=arctic(4585,TRACES[72]);
STATE_TRACES[4481]=arctic(4481,{of:72,read:()=>({}),parts:()=>[]});
STATE_TRACES[4482]=arctic(4482,{
  of:72,holes:'ground',read:()=>({}),
  scaffold:[{columns:[0,48],footprint:[.875,4.875,16.375,12.625],returnRow:41}],
  parts:()=>[closedBox('foundation',5.5,0,9,11,2,14)],
});

function arcticTower(sprite,pairedSprite,frame=false){
  return arctic(sprite,{pairedSprite,of:74,steps:{cut:.25,wing:.5,crown:.5,plantX:.25,plantZ:.25},
    read(){return frame?{x0:-1,x1:15,z0:1,z1:23.5,cut:14.25,eaves:83,wing:56,crown:91,plantX:4,plantZ:4.25}
      :{x0:1.25,x1:15,z0:2.25,z1:24.5,cut:12.25,eaves:85.5,wing:48,crown:93.5,plantX:4,plantZ:4.25};},
    parts(g){
      const high=closedBox('tower',g.x0,0,g.z0,g.x1,g.eaves,g.cut);
      const low=closedBox('wing',g.x0,0,g.cut,g.x1,g.wing,g.z1);
      const tower={kind:'cells',name:'tower',xs:[g.x0,g.x1-.625,g.x1],zs:[g.z0,g.cut-.625,g.cut+.625,g.z1],
        heights:[[g.eaves,g.eaves],[g.eaves,null],[g.eaves,g.eaves]]};
      return [
        ...(frame?[high,low]:[tower]),
        closedBox('roof-plant',g.x0+g.plantX,g.eaves-.125,g.z0+g.plantZ,g.x0+g.plantX+5.75,g.crown,g.z0+g.plantZ+9.25),
        ...(frame?[
          closedBox('lift-core',g.x1-3,0,g.cut,g.x1-.25,g.eaves,g.cut+2),
          ...[1.5,3.5,5.75].map((d,i)=>closedBox('scaffold-'+i,g.x0+d,0,g.z1-1,g.x0+d+.35,g.eaves-5,g.z1-.65)),
        ]:[]),
      ];
    },
  });
}
TRACES[74]=TRACES[75]=arcticTower(4491,4492);
TRACES[76]=TRACES[77]=arcticTower(4586,4587);
STATE_TRACES[4489]=arcticTower(4489,4490,true);

/* Tropical drawings include the yard as well as the building. The exporter
   samples this layer separately on the horizontal parcel. */
const tropic=(sprite,trace)=>({...trace,sprite,climate:2,terrain:true});
const yard=(sprite,of,climate=2)=>({sprite,of,climate,terrain:true,read:()=>({}),parts:()=>[]});
STATE_TRACES[4487]={...yard(4487,74,1),pairedSprite:4488};
function plotFence(height,slats){
  if(slats)return Array.from({length:16},(_,j)=>[2*j,33+2*j]).flat().map(px=>{
    const screen=px+.5-31,[x,,z]=onGround(screen,Math.abs(screen)/2,[0,0]);
    return closedBox('fence-post-'+px,x-.12,0,z-.12,x+.12,height+(screen>0?1:0),z+.12);
  });
  return [
    closedBox('fence-back-right',0,-.125,-.125,16.5,height+2,.3),
    closedBox('fence-front-left',0,0,15.5,16.25,height,16),
    closedBox('fence-back-left',-.125,0,0,.3,height,16.25),
    closedBox('fence-front-right',15.5,0,0,16.25,height,16.25),
    closedBox('fence-left-pier',-.25,0,15.125,.55,height+4,16.125),
    closedBox('fence-right-pier',15.125,0,-.25,16.55,height+4.75,.55),
  ];
}
function pitchedHouse(sprite,axis,shape,{of,fence=0,slats=false,open=false}={}){
  return tropic(sprite,{
    of,...(slats?{holes:'ground'}:{}),steps:{m:.25},
    read(){return shape;},
    parts(g){
      const {x0,z0,x1,z1,eaves,ridge,m,roofX=0,roofZ=0,rise}=g;
      const overhang=roofX>0||roofZ>0;
      const lo=axis==='z'?z0-roofZ:x0-roofX,hi=axis==='z'?z1+roofZ:x1+roofX;
      return [
        {...walls(g,'walls-house'),top:overhang&&!open},
        {kind:'gable',name:'roof-house',x0:x0-roofX,z0:z0-roofZ,x1:x1+roofX,z1:z1+roofZ,eaves,ridge,m,axis,open,bottom:overhang&&!open,
          ridgeAt:(x,z)=>ridge+rise*(1-((axis==='z'?z:x)-lo)/(hi-lo))},
        ...(fence?plotFence(fence,slats):[]),
      ];
    },
  });
}
TRACES[78]=pitchedHouse(4590,'z',{x0:1.25,x1:11.375,z0:-.25,z1:9.875,eaves:14,ridge:20.25,m:6.5,roofZ:.5,rise:1.5},{fence:3});
TRACES[79]=pitchedHouse(4593,'z',{x0:.625,x1:9.875,z0:3.375,z1:12.875,eaves:12.5,ridge:17,m:5.5,rise:.5},{fence:3});
TRACES[80]=pitchedHouse(4596,'x',{x0:3.375,x1:13.625,z0:4.875,z1:10.875,eaves:8.5,ridge:13,m:7.875,roofZ:.25,rise:.5},{fence:3,slats:true});
TRACES[84]=pitchedHouse(4607,'z',{x0:2.125,x1:13.375,z0:-.875,z1:6.375,eaves:16,ridge:21.5,m:6.25,roofZ:.25,rise:1},{fence:4});
STATE_TRACES[4589]=pitchedHouse(4589,'z',{x0:1,x1:11.375,z0:-.125,z1:9.375,eaves:12.5,ridge:20,m:6.25,roofZ:.75,rise:1.5},{of:78,open:true});
STATE_TRACES[4592]=pitchedHouse(4592,'z',{x0:.625,x1:9.625,z0:3.375,z1:12.875,eaves:12,ridge:16.5,m:5.375,rise:0},{of:79,open:true});
STATE_TRACES[4595]=pitchedHouse(4595,'x',{x0:3.25,x1:13.5,z0:5.5,z1:10.5,eaves:7.75,ridge:12.25,m:7,roofX:.25,roofZ:.5,rise:1},{of:80,open:true,slats:true});
STATE_TRACES[4606]=pitchedHouse(4606,'z',{x0:2.125,x1:13.625,z0:-.875,z1:6.375,eaves:15.5,ridge:21,m:7.5,rise:0},{of:84,open:true});
for(const [sprite,id] of [[4588,78],[4591,79],[4594,80],[4605,84]]){
  const trace=TRACES[id];
  STATE_TRACES[sprite]=tropic(sprite,{of:id,read:()=>({...trace.read(),eaves:1.5}),
    parts:g=>[ring('footing',g.x0,g.z0,g.x1,g.z1,.75,g.eaves,.25)]});
}
for(const [sprite,id] of [[4601,82],[4608,85],[4611,86],[4620,89],[4623,90]])
  STATE_TRACES[sprite]=yard(sprite,id);
STATE_TRACES[4620].groundPixelCells=true;

// Uncovered grass, earth and stones along the front point of these parcels.
const house81Grass=(bottom,stone=34)=>[[28,-3],[29,-3],[stone,-3],[32,-3],[35,-3],[36,-3],[38,-3],[27,-2],
  [28,-2],[30,-2],[33,-2],[35,-2],[29,-1],[32,-1],[30,0],[31,0]].map(([x,y])=>[x,bottom+y]);
TRACES[81]=tropic(4597,{
  uvDensity:6,
  groundPixelCells:true,
  groundGrass:house81Grass(31),
  mirroredRoofSlopes:['roof-main-roof-x0','roof-wing-roof-z0'],
  steps:{annex:.25,low:.5},
  read(){return {x0:4.375,x1:10.375,z0:3,z1:13.375,eaves:6,ridge:9.75,annex:5.75,low:5.25,xm:6.5};},
  parts(g){return [
    closedBox('walls-main',g.x0,0,g.z0,g.x1,g.eaves,g.z1-g.annex),
    {kind:'gable',name:'roof-main',x0:g.x0,z0:g.z0-.25,x1:g.x1,z1:g.z1-g.annex+.25,eaves:g.eaves,ridge:g.ridge,axis:'z',m:g.xm,bottom:true},
    ...roofedBlock('wing',g.x0,g.z1-g.annex+.75,g.x1-3,g.z1,1.5,g.low,'x',g.z1-g.annex/2),
  ];},
});
TRACES[82]=tropic(4603,{
  steps:{crown:.5,setback:.25},
  read(offset){return {...footprint(offset,[2.5,90.5],[55.5,87.5]),x1:11.625,z0:-.875,eaves:67.5,crown:75,setback:2.5};},
  parts(g){return [
    walls(g),
    closedBox('roof-penthouse',g.x0+.5,g.eaves-.125,g.z0+.5,g.x1-.5,g.crown,g.z1-g.setback),
    closedBox('roof-cornice',g.x0-.2,g.eaves-1,g.z0-.2,g.x1+.2,g.eaves+.4,g.z1+.2),
  ];},
});
STATE_TRACES[4602]={...TRACES[82],sprite:4602,of:82};
TRACES[83]=tropic(4604,{
  uvDensity:6,
  groundPixelCells:true,
  facadeDonors:{'walls-z0':'walls-x1'},
  steps:{portico:.5,d:.25},
  read(){return {x0:.75,x1:16.625,z0:.625,z1:12.375,eaves:25.5,portico:13.5,d:1.5};},
  parts(g){return [
    closedBox('plinth',g.x0+.75,0,g.z0+.75,g.x1-.75,2.5,g.z1-g.d-.75),
    closedBox('walls',g.x0,2.5,g.z0,g.x1,g.eaves,g.z1-g.d),
    closedBox('portico',g.x0,g.portico,g.z1-g.d,g.x1,g.eaves,g.z1),
    {kind:'gable',name:'pediment',x0:3.625,z0:g.z1-1.25,x1:13.625,z1:g.z1,
      axis:'z',m:9.125,eaves:g.eaves,ridge:g.eaves+7.75,bottom:true},
    closedBox('roof-light',11.5,g.eaves-.05,5.375,15.125,g.eaves+.875,7.375),
    ...[0,.31,.65,.92].map((n,i)=>{
      const x=g.x0+n*(g.x1-g.x0);return closedBox('column-'+i,x,0,g.z1-.8,x+.65,g.portico,g.z1-.15);
    }),
  ];},
});
TRACES[85]=tropic(4610,{
  steps:{x1:0,z0:0,crown:.5,plantX:.25,plantZ:.25},
  read(offset){return {...footprint(offset,[7.5,56.5],[56.5,56.5]),eaves:45,crown:54,plantX:5,plantZ:5};},
  parts(g){return [
    walls(g),
    closedBox('roof-plant',g.x0+g.plantX,g.eaves-.125,g.z0+g.plantZ,g.x0+g.plantX+3.75,g.crown,g.z0+g.plantZ+3.75),
    ...Array.from({length:4},(_,i)=>{
      const y1=14.125+9*i,y0=y1-2.25,depth=1.25;
      return [
        closedBox('balcony-left-'+i,g.x0+.5,y0,g.z1-.125,g.x0+3.75,y1,g.z1+depth),
        ...[1,5].map((z,j)=>closedBox(`balcony-right-${i}-${j}`,g.x1-.125,y0,g.z0+z,g.x1+depth,y1,g.z0+z+3.25)),
        {kind:'cells',name:'balcony-corner-'+i,y0,xs:[g.x1-1.75,g.x1-.125,g.x1+depth],
          zs:[g.z1-2.25,g.z1-.125,g.z1+depth],heights:[[null,y1],[y1,y1]]},
      ];
    }).flat(),
  ];},
});
STATE_TRACES[4609]={...TRACES[85],sprite:4609,of:85,parts:g=>TRACES[85].parts(g).filter(p=>!p.name.startsWith('balcony'))};
TRACES[86]=tropic(4613,{
  steps:{overhang:.25,upper:.5},
  read(){return {x0:.875,x1:15.875,z0:1.625,z1:14.375,eaves:37,upper:26.5,overhang:1.75};},
  parts(g){return [
    walls(g),
    ...[g.upper-12,g.upper].map((y,i)=>closedBox('balcony-'+i,g.x0-g.overhang,y,g.z0-g.overhang,g.x1+g.overhang,y+.75,g.z1+g.overhang)),
  ];},
});
STATE_TRACES[4612]={...TRACES[86],sprite:4612,of:86};
function steppedOffices(sprite,pairedSprite,frame=false){
  return tropic(sprite,{pairedSprite,of:87,steps:{a:.25,b:.25,h1:.5,h2:.5,antenna:.5,side:.25,right:.5},
    read(){return {x0:3,x1:11,z0:5.5,z1:28.5,a:10.75,b:20.5,eaves:frame?91:89,h1:frame?69:66,h2:frame?31:27,antenna:102,side:15.5,right:31};},
    parts(g){
      const tower=(name,z0,z1,h,open=false)=>({...closedBox(name,g.x0,0,z0,g.x1,h,z1),top:!open});
      return [
        tower('high-tower',g.z0,g.a,g.eaves,frame),
        tower('middle-tower',g.a,g.b,g.h1),
        tower('street-wing',g.b,g.z1,g.h2),
        closedBox('side-wing',g.x1,0,g.z0,g.side,g.right,g.a),
        ...(frame?[]:[closedBox('antenna',g.x1-2,g.eaves-.125,g.z0+.5,g.x1-1.7,g.antenna,g.z0+.8)]),
      ];
    },
  });
}
TRACES[87]=TRACES[88]=steppedOffices(4618,4619);
// The steps conceal whole storeys on the donor walls. Repeat one complete
// bay from the exposed street wing on the inferred back walls.
TRACES[87].rearFacadeTile={
  source:'street-wing-z1',rect:[5,8,5,6],parts:['high-tower','middle-tower','street-wing','side-wing'],
};
STATE_TRACES[4614]={...yard(4614,87),pairedSprite:4615};
const steppedFrame=steppedOffices(4616,4617,true);
STATE_TRACES[4616]={...steppedFrame,
  read:()=>({...steppedFrame.read(),eaves:56,h1:52,h2:21,right:19}),
  parts(g){return steppedFrame.parts(g).flatMap(({name,x0,z0,x1,z1,y1})=>[
    closedBox(name+'-footing',x0,0,z0,x1,1,z1),
    ...Array.from({length:Math.floor(y1/11)},(_,i)=>{
      const y=(i+1)*11;
      return closedBox(name+'-deck-'+(i+1),x0+.75,y-.45,z0+.75,x1-.75,y,z1-.75);
    }),
  ]);},
  scaffold:[
    {columns:[0,27],footprint:[3,20.5,11,28.5],returnRow:80},
    {columns:[27,47],footprint:[3,10.75,11,20.5],returnRow:48},
    {columns:[47,74],footprint:[3,5.5,11,10.75],returnRow:42},
    {columns:[74,96],footprint:[11,5.5,15.5,10.75],returnRow:65},
  ],
};
TRACES[89]=tropic(4622,{
  uvDensity:6,
  groundPixelCells:true,
  steps:{plantX:.25,plantZ:.25,crown:.5},
  read(offset){return {...footprint(offset,[4.5,51.5],[59.5,51.5]),eaves:38,plantX:6,plantZ:3,crown:48};},
  parts(g){
    const x=g.x0+g.plantX,z=g.z0+g.plantZ;
    const deck=g.eaves-1.25;
    const left=4.625,right=6.875,recess=g.z1-1.25;
    const wall={h:deck,top:false};
    return [
      {kind:'cells',name:'walls',xs:[g.x0,left,right,g.x1],zs:[g.z0,recess,g.z1],
        heights:[[wall,wall,wall],[wall,null,wall]]},
      {...closedBox('entrance-lintel',left,9.375,recess,right,deck,g.z1),top:false},
      {...closedBox('entrance-threshold',left,0,recess,right,.125,g.z1)},
      ring('roof-parapet',g.x0,g.z0,g.x1,g.z1,.5,g.eaves,deck,deck),
      ring('roof-plant',x,z,x+4.5,z+4.5,.65,g.crown,g.crown-2.75,deck-.125),
    ];
  },
});
STATE_TRACES[4621]={...TRACES[89],sprite:4621,of:89,samplePixelCells:true};

function tropicalTower(sprite,frame=false){
  return tropic(sprite,{
    of:90,steps:{towerX:.25,towerZ:.25,tower:.5,spire:.5,rise:.5},
    read(offset){return {...footprint(offset,[3.5,18.5-offset[1]],[60.5,18.5-offset[1]]),
      eaves:frame?21:22,towerX:frame?8.5:7.25,towerZ:frame?6.75:7.5,tower:frame?38.5:79.5,spire:frame?47:99.5,rise:frame?0:6};},
    parts(g){
      const antennaX=g.x1-g.towerX+.25,antennaZ=g.z0+2;
      if(frame)return [
        {...walls(g,'podium'),top:false},
        {...closedBox('tower',g.x1-g.towerX,0,g.z0,g.x1,g.tower,g.z0+g.towerZ),top:false},
        closedBox('hoist',antennaX,g.tower-.125,antennaZ,antennaX+.5,g.spire,antennaZ+.5),
      ];
      // The source windows run horizontally across one diagonal frontage.
      // Keep its rectangular wall separate from the sloping crown.
      const x=g.x1,z=g.z0,span=g.towerX;
      const plan=[[x-span,z+span],[x-span-3.75,z+span-3.75],[x-3.75,z+.25],[x,z]];
      const crown=[g.tower+g.rise+2.5,g.tower+4,g.tower-4.5,g.tower-3.5];
      const ring=height=>plan.map(([x,z])=>[x,height,z]);
      return [
        {kind:'cells',name:'podium',xs:[g.x0,x-4.625,x-.625,x],zs:[z,g.z1-3.25,g.z1],
          heights:[[g.eaves,g.eaves,g.eaves],[g.eaves,null,g.eaves]]},
        {kind:'loft',name:'tower',rings:[ring(0),ring(g.tower-5),plan.map(([x,z],i)=>[x,crown[i],z])]},
        {kind:'frustum',name:'mast-base',x0:antennaX-.5,x1:antennaX+.75,z0:antennaZ-.5,z1:antennaZ+.75,y0:g.tower,
          X0:antennaX,X1:antennaX+.25,Z0:antennaZ,Z1:antennaZ+.25,y1:g.spire-8,bottom:true},
        closedBox('antenna',antennaX,g.spire-8,antennaZ,antennaX+.25,g.spire,antennaZ+.25),
      ];
    },
  });
}
TRACES[90]={...tropicalTower(4625),uvDensity:4,samplePixelCells:true};
const tropicalFrame=tropicalTower(4624,true);
STATE_TRACES[4624]={...tropicalFrame,
  read:offset=>({...tropicalFrame.read(offset),eaves:15,tower:28.5}),
  parts:g=>tropicalFrame.parts(g).filter(p=>p.name!=='hoist'),
  scaffold:[
    {columns:[0,30],footprint:[2.625,1.625,16.875,15.875],returnRow:35},
    {columns:[30,64],footprint:[8.375,1.625,16.875,8.375],returnRow:21},
  ],
};

/* Toyland unwraps the whole object. The complete forms are shared by the
   wrapped stage's exposed upper portion and the final native stage. */
const toy=(sprite,trace)=>({...trace,sprite,climate:3});
const flare=(name,x0,z0,x1,z1,y0,X0,Z0,X1,Z1,y1)=>({kind:'frustum',name,x0,z0,x1,z1,y0,X0,Z0,X1,Z1,y1,bottom:true});
function dome(name,cx,cz,sections,sides=12){
  return {kind:'loft',name,rings:sections.map(([y,rx,rz])=>Array.from({length:sides},(_,i)=>{
    const a=2*Math.PI*i/sides;return [cx+rx*Math.cos(a),y,cz+rz*Math.sin(a)];
  }))};
}
function pitched(name,g,axis='x',overhang=.5){
  const {x0,z0,x1,z1,eaves,ridge}=g;
  return [
    walls(g,'walls-'+name),
    {kind:'gable',name:'roof-'+name,x0:x0-overhang,z0:z0-overhang,x1:x1+overhang,z1:z1+overhang,eaves,ridge,
      axis,m:g.m??(axis==='x'?(z0+z1)/2:(x0+x1)/2),bottom:true},
  ];
}
TRACES[91]=toy(4629,{
  read:()=>({x0:4.125,x1:14.875,z0:3.625,z1:14.375,eaves:35,ridge:77}),
  parts(g){
    const {x0,z0,x1,z1,eaves,ridge}=g,cx=(x0+x1)/2,cz=(z0+z1)/2;
    return [
      walls(g,'church'),
      closedBox('roof-eaves',x0-.5,eaves-1,z0-.5,x1+.5,eaves+1,z1+.5),
      closedBox('belfry',x0+.75,eaves,z0+.75,x1-.75,eaves+8,z1-.75),
      flare('roof-spire',x0+.5,z0+.5,x1-.5,z1-.5,eaves+7,cx-.22,cz-.22,cx+.22,cz+.22,ridge-5),
      closedBox('spire-tip',cx-.25,ridge-6,cz-.25,cx+.25,ridge+2,cz+.25),
    ];
  },
});
function raisedToy(sprite,green){
  return toy(sprite,{
    steps:{base:.5,cap:.5},
    read:()=>green?{x0:1.75,x1:14.5,z0:1.25,z1:14,eaves:38.25,ridge:53,base:0,cap:75.5}
      :{x0:3.25,x1:16.5,z0:3.25,z1:15.5,eaves:59.25,ridge:73.25,base:29,cap:74},
    parts(g){
      const {x0,z0,x1,z1,eaves,ridge,base,cap}=g,cx=(x0+x1)/2,cz=(z0+z1)/2;
      return [
        closedBox('living-block',x0+1.5,base,z0+1.5,x1-1.5,eaves,z1-1.5),
        ...[x0+.3,x1-1.1].flatMap((x,i)=>[z0+.3,z1-1.1].map((z,j)=>closedBox('column-'+i+j,x,0,z,x+.8,eaves,z+.8))),
        ...(green?[]:[closedBox('balcony',x0+.7,14,z0+.7,x1-.7,25,z1-.7)]),
        flare('roof-crown',x0-.35,z0-.35,x1+.35,z1+.35,eaves-1,x0+2.25,z0+2.25,x1-2.25,z1-2.25,ridge),
        ...(green?[
          closedBox('lantern',cx-1.4,ridge-.25,cz-1.4,cx+1.4,ridge+4,cz+1.4),
          flare('roof-lantern',cx-1.9,cz-1.9,cx+1.9,cz+1.9,ridge+4,cx-.2,cz-.2,cx+.2,cz+.2,cap),
        ]:[closedBox('roof-panel',cx-2.25,ridge-.1,cz-2.25,cx+2.25,cap,cz+2.25)]),
      ];
    },
  });
}
TRACES[92]=raisedToy(4632,false);
TRACES[94]=raisedToy(4638,true);

TRACES[93]=toy(4635,{
  steps:{split:.25,wing:.5},
  read:()=>({x0:.5,x1:15.25,z0:.625,z1:13.25,eaves:11,ridge:16.5,split:8.75,wing:2}),
  parts(g){return [
    ...pitched('cottage',{...g,x1:g.split},'x',.5),
    ...pitched('annex',{...g,x0:g.split,z1:g.z1-1.5,eaves:g.wing,ridge:g.wing+5},'x',.5),
    closedBox('chimney',g.x0+2.125,g.eaves,g.z0+2.25,g.x0+3.375,g.ridge+10,g.z0+3.5),
  ];},
});
function blueToy(sprite,aerial){
  return toy(sprite,{
    ...(aerial?{uvDensity:6}:{}),
    read:()=>aerial
      ?{x0:2.25,x1:13.875,z0:-1.5,z1:13.5,eaves:19.875,ridge:21.25,m:6.75}
      :{x0:2.125,x1:13.875,z0:.875,z1:13.375,eaves:20,ridge:26.5,m:7.75},
    parts(g){
      const [body,roof]=pitched('home',g,aerial?'x':'z',.5);
      if(!aerial)return [body,roof,
        closedBox('chimney',g.x0+.5,g.eaves,g.z1-3.75,g.x0+1.75,g.ridge+5,g.z1-2.5),
        closedBox('aerial-mast',11.875,22,9.125,12.225,38.125,9.475),
        closedBox('aerial-rail-0',11.5,37.5,6.25,12.1,38.15,13.125),
        closedBox('aerial-rail-1',13.375,37.75,6.75,13.875,38.25,13.125),
        ...[7,9.3,11.25,12.875].map((z,i)=>
          closedBox('aerial-crossbar-'+i,11.625,37.875,z-.125,13.625,38.125,z+.125)),
      ];
      return [
        body,{...roof,x1:roof.x1-.25,z0:roof.z0+.25,z1:roof.z1-.25},
        closedBox('chimney',g.x0+1.25,g.eaves,g.z1-4.25,g.x0+2.5,g.ridge+7.75,g.z1-3),
        closedBox('vent',g.x0+3.5,g.eaves,g.z1-5,g.x0+4.25,g.ridge+12.5,g.z1-4.25),
        closedBox('aerial-mast',g.x1-2,g.eaves,g.m,g.x1-1.75,g.ridge+5,g.m+.25),
        closedBox('aerial-crossbar',g.x1-4,g.ridge+4,g.m,g.x1-.25,g.ridge+4.25,g.m+.25),
        closedBox('front-step',13.5,0,5.5,15.55,3.5,9.55),
      ];
    },
  });
}
TRACES[95]=blueToy(4641,false);
TRACES[95].uvDensity=6;
TRACES[95].groundContact=true;
TRACES[95].extendBlueRoof=['roof-home-roof-x1'];
TRACES[95].mirroredRoofSlopes=['roof-home-roof-x0'];
TRACES[97]=blueToy(4647,true);
TRACES[96]=toy(4644,{
  read:()=>({x0:2.125,x1:13.875,z0:1.5,z1:13.375,eaves:44}),
  parts(g){return [
    walls(g,'walls',g.eaves-3),
    ring('roof-terrace',g.x0-.4,g.z0-.4,g.x1+.4,g.z1+.4,1.25,g.eaves,g.eaves-2.7,g.eaves-3),
    closedBox('drain',g.x0+.3,g.eaves-9,g.z1-.7,g.x0+.85,g.eaves+5.25,g.z1-.15),
    closedBox('entry-step',g.x0+1,0,g.z1-.2,g.x0+3.75,1.5,g.z1+1),
  ];},
});
TRACES[98]=toy(4650,{
  read:()=>({x0:0,x1:17,z0:-.5,z1:16.5,eaves:66,ridge:75}),
  parts(g){return [
    closedBox('office',g.x0,5,g.z0,g.x1,g.eaves,g.z1),
    closedBox('roof-cornice',g.x0-.3,g.eaves-3,g.z0-.3,g.x1+.3,g.eaves+.25,g.z1+.3),
    closedBox('roof-plant',g.x0+7,g.eaves,g.z0+3,g.x0+11.25,g.ridge,g.z0+7.25),
    ...[g.x0+.45,g.x1-1.45].flatMap((x,i)=>[g.z0+.45,g.z1-1.45].map((z,j)=>closedBox('support-'+i+j,x,0,z,x+1,9,z+1))),
  ];},
});
TRACES[99]=TRACES[100]=toy(4655,{
  pairedSprite:4656,
  uvDensity:3,
  steps:{shaft:.5,toe:.5},
  read:()=>({x0:1.25,x1:13,z0:5,z1:10.125,eaves:57.75,ridge:58.25,shaft:16.875,toe:31.125}),
  parts(g){
    const cz=(g.z0+g.z1)/2;
    const sections=[[g.x0,20.83,3.79],[g.x0+2,24.67,4.92],[g.shaft,24.75,4.625],[g.shaft+3.5,19.55,6.92],
      [g.shaft+7,22,7.935],[g.toe-4,18.53,7.56],[g.toe-1.5,14.875,6.79],[g.toe,7.04,4.71]];
    const [shaft,roof]=pitched('boot-shaft',g,'z',.65);
    return [
      {kind:'loft',name:'boot-foot',rings:sections.map(([x,top,r],i)=>{
        const centre=cz+(i<3?.5:-.25),sole=r*(i<3?.48:.605);
        return [
          [x,0,centre+sole],[x,top*.32,centre+r],[x,top*.76,centre+r*.88],[x,top,centre+r*.45],
          [x,top,centre-r*.45],[x,top*.76,centre-r*.88],[x,top*.32,centre-r],[x,0,centre-sole],
        ];
      })},
      shaft,{...roof,x0:roof.x0-1,x1:roof.x1+1.75,z0:roof.z0-.375,z1:roof.z1-.625},
      closedBox('chimney',g.x0+.5,g.eaves,cz+.5,g.x0+2.125,g.ridge+2,cz+2.125),
    ];
  },
});
TRACES[101]=toy(4659,{
  read:()=>({x0:.75,x1:15,z0:2.25,z1:14.5,eaves:64.5}),
  parts(g){return [
    walls(g,'walls',g.eaves-2.75),
    ring('roof-garden',g.x0,g.z0,g.x1,g.z1,1.25,g.eaves,g.eaves-2.5,g.eaves-2.75),
  ];},
});
TRACES[102]=toy(4662,{
  uvDensity:6,
  reviewNote:'Sněhové texely širokých čelních ploch spritu 4662 se přenášejí kolem kopule po stejných výškových pásech. Původní vstup a ledová základna mají vlastní texturu.',
  groundPixelCells:true,
  terrain:true,
  icePixels:[[156,204,220],[188,224,252],[180,220,236],[24,80,108]],
  rearSnowSwatch:[[14,16],[15,16],[17,16],[18,16],[17,17],[19,17],[20,17],[22,17],
    [22,18],[23,18],[25,18],[19,18],[16,18],[17,19],[20,19],[22,19]],
  materialSwatch:{part:'entrance-vault-',pixels:[
    [40,17],[41,17],[42,17],[41,16],[40,18],[41,18],[42,18],[42,16],
    [40,19],[41,19],[42,19],[39,17],[40,20],[41,20],[42,20],[42,21],
  ]},
  // Repeat the well-exposed front snow within its own height band. Keep the
  // directly seen portal and the surrounding front panels registered to 4662.
  surfaceDonors:Object.fromEntries(Array.from({length:6},(_,band)=>
    [6,5,4,3,2,2,3,4,5,6,7,7,6].map((donor,i)=>[`igloo-band-${band}-${10+i}`,`igloo-band-${band}-${donor}`])).flat()),
  read:()=>({cx:6.5,cz:8.75,eaves:12,rz:5.4}),
  parts(g){
    const sections=[0,15,30,45,60,75,89].map(degrees=>{
      const a=degrees*Math.PI/180;
      return [g.eaves*Math.sin(a),6*Math.cos(a),g.rz*Math.cos(a)];
    });
    const igloo=dome('igloo',g.cx,g.cz,sections,24);
    // Recess the wall behind the portal while keeping the exterior dome round.
    for(const ring of igloo.rings.slice(0,2))for(const p of ring){
      if(p[0]>10.5&&Math.abs(p[2]-9)<1.15)p[0]=10.5;
    }
    // Extrude each solid part of the arch, leaving its centre open.
    const at=(a,rise,radius)=>[rise*Math.sin(a),9+radius*Math.cos(a)];
    const entrance=Array.from({length:8},(_,i)=>{
      const a=i*Math.PI/8,b=(i+1)*Math.PI/8;
      const section=[at(a,5.8,2.1),at(b,5.8,2.1),at(b,4.2,1.1),at(a,4.2,1.1)];
      return {kind:'loft',name:'entrance-vault-'+i,rings:[9.5,12.5].map(x=>section.map(([y,z])=>[x,y,z]))};
    });
    return [igloo,...entrance,closedBox('entrance-floor',9.5,0,7.875,11.8,.125,10.125)];
  },
});
TRACES[103]=toy(4665,{
  steps:{small:.5},
  read:()=>({x0:3.75,x1:10.5,z0:4.25,z1:9,eaves:22,small:23.5}),
  parts(g){return [[g.x0,g.z1,4.375,g.eaves],[g.x1,g.z0,4,g.small]].flatMap(([x,z,r,h],i)=>[
    dome('tent-'+i,x,z,[[0,r,r],[h-5,.65,.65],[h-2,.35,.35]],12),
    closedBox('pole-'+i,x-.18,h-4,z-.18,x+.18,h,z+.18),
  ]);},
});
TRACES[104]=toy(4668,{
  read:()=>({x0:2.375,x1:12.5,z0:1.875,z1:12,eaves:41,ridge:52.5}),
  parts(g){return [
    ...pitched('shop',g,'z',.625),
    closedBox('canopy',g.x0-.75,11,g.z1-.5,g.x1+.75,12.5,g.z1+1.625),
    closedBox('chimney',g.x0+3.875,g.eaves+1.75,g.z1-3.25,g.x0+4.75,g.ridge+10.75,g.z1-2.375),
    dome('chimney-cap',g.x0+4.31,g.z1-2.81,[[g.ridge+9.75,1.15,1.15],[g.ridge+11.25,.85,.85]],8),
  ];},
});
TRACES[105]=toy(4671,{
  steps:{annex:.5},
  read:()=>({x0:2.625,x1:14.125,z0:1.875,z1:12,eaves:44.5,ridge:55.5,annex:11.75}),
  parts(g){
    const cx=(g.x0+g.x1)/2-1.375,cz=(g.z0+g.z1)/2-1;
    return [
      ...pitched('office',g,'x',.5),
      ...pitched('porch',{...g,x0:g.x0+.75,x1:g.x1-1.25,z0:g.z1-.25,z1:g.z1+3,eaves:g.annex,ridge:g.annex+4},'x',.45),
      closedBox('chimney',cx-.65,g.eaves+2.75,cz-.65,cx+.65,g.ridge+9.25,cz+.65),
      dome('chimney-cap',cx,cz,[[g.ridge+7.75,2.4,2.4],[g.ridge+10.5,1.85,1.85]],8),
    ];
  },
});
TRACES[106]=toy(4674,{
  steps:{wing:.5},
  read:()=>({x0:3,x1:13.5,z0:2.25,z1:12.625,eaves:66.25,ridge:72.75,wing:1}),
  parts(g){return [
    ...pitched('tower',g,'z',.625),
    closedBox('entry-wing',g.x0-.5,0,g.z1-.125,g.x0+4.875,g.wing,g.z1+1.5),
  ];},
});
TRACES[107]=toy(4694,{
  read:()=>({cx:7.5,cz:7.5,eaves:25.25}),
  parts(g){
    const {cx,cz,eaves}=g;
    const headX=cx+.725,headZ=cz+.625;
    return [
      closedBox('pedestal',cx-3.75,0,cz-3.75,cx+3.75,19,cz+3.75),
      dome('collar',cx+2,cz-.25,[[18.75,4.368,2.373],[24.625,5.2,2.825],[25.825,4.628,2.514],[eaves+5,1.8,1.8]],8),
      dome('head',headX,headZ,[[eaves+3.93,1.63,1.558],[eaves+8.91,3.7,3.5],[eaves+15.77,5.005,4.62],
        [eaves+24.6,5.23,5.063],[eaves+32.44,3.88,3.764],[eaves+39.3,.76,.76]]),
      ...[-1,1].map(side=>dome(side<0?'left-ear':'right-ear',headX+side*4.25,cz+2.325,
        [[40,.5,.55],[42,1.1,.95],[44,.65,.55]],8)),
      dome('cap-tip',headX-.25,headZ+.25,[[64.25,1.05,1],[67.25,.35,.35]],8),
      dome('nose',cx+.225,cz+3.125,[[eaves+12.625,.9,1.05],[eaves+16.625,1.35,1.125],[eaves+20.625,.6,.45]],8),
    ];
  },
});
function teapotRings(path,radii,up){
  return path.map((point,i)=>{
    const prev=path[Math.max(0,i-1)],next=path[Math.min(path.length-1,i+1)];
    const direction=next.map((n,k)=>(n-prev[k])/(k===1?2:1)),length=Math.hypot(...direction);
    const t=direction.map(n=>n/length);
    const normal=[t[1]*up[2]-t[2]*up[1],t[2]*up[0]-t[0]*up[2],t[0]*up[1]-t[1]*up[0]];
    const n=normal.map(v=>v/Math.hypot(...normal));
    const b=[n[1]*t[2]-n[2]*t[1],n[2]*t[0]-n[0]*t[2],n[0]*t[1]-n[1]*t[0]];
    return Array.from({length:8},(_,j)=>{
      const a=j*Math.PI/4;
      return point.map((v,k)=>v+(k===1?2:1)*radii[i]*(n[k]*Math.cos(a)+b[k]*Math.sin(a)));
    });
  });
}
TRACES[108]=toy(4697,{
  uvDensity:6,
  potTextureDonor:['pot-band-2-4','pot-band-2-3'],
  materialSwatch:{part:'pot',pixels:[
    [12,23],[13,23],[14,23],[15,23],[12,24],[13,24],[14,24],[15,24],
    [12,25],[13,25],[14,25],[15,25],[12,26],[13,26],[14,26],[15,26],
  ]},
  handleSwatch:[[31,0],[32,0],[29,3],[30,2],[28,3],[29,5],[30,6],[31,7],
    [29,7],[30,7],[32,7],[34,7],[28,8],[29,8],[31,8],[35,8]],
  read:()=>({cx:9,cz:8.625,eaves:18.75,ridge:21}),
  parts(g){
    const {cx,cz,eaves,ridge}=g;
    const grip=[[cx+3.625,eaves-.75,cz-.75],[cx+4.875,eaves+11.2,cz-.75],[cx+6.25,eaves+9.45,cz-.75],
      [cx+6.875,eaves+3.5,cz-.75],[cx+4.875,eaves-4,cz-.75]];
    // Slide the upper arc along the source camera ray to keep its trace
    // without putting the handle as high above the lid in the side view.
    for(const [i,shift] of [1.4,1.25,.5].entries()){
      grip[i+1][0]-=shift;
      grip[i+1][1]-=2*shift;
      grip[i+1][2]-=shift;
    }
    const rounded=[grip[0],...grip.slice(1,-1).flatMap((point,i)=>{
      const incoming=point.map((v,k)=>v*.76+grip[i][k]*.24);
      const outgoing=point.map((v,k)=>v*.76+grip[i+2][k]*.24);
      return [incoming,point.map((v,k)=>(incoming[k]+2*v+outgoing[k])/4),outgoing];
    }),grip.at(-1)];
    const pouring=[[cx-3.25,6.5,cz+1.2],[cx-4.15,7.1,cz+2.8],[cx-5.05,8.25,cz+3.65]];
    const spout=teapotRings(pouring,[1.12,.85,.67],[0,1,0]),tip=pouring.at(-1),neck=pouring.at(-2);
    const inset=spout.at(-1).map(point=>point.map((v,k)=>tip[k]+(v-tip[k])*.54));
    spout.push(inset,inset.map(point=>point.map((v,k)=>v+(neck[k]-tip[k])*.48)));
    return [
      dome('pot',cx,cz,[[0,3.6,3.5],[2,4.9,4.65],[6,5.5,5.25],[eaves-3,5.25,5],[eaves,4.2,4.1]]),
      dome('lid',cx,cz,[[eaves-.15,4.35,4.25],[ridge-1,3.55,3.5],[ridge,.9,.9]],12),
      {kind:'loft',name:'handle',rings:teapotRings(rounded,rounded.map(()=>.66),[0,0,1])},
      {kind:'loft',name:'spout',rings:spout},
    ];
  },
});
TRACES[109]=toy(4698,{
  uvDensity:6,
  // These bounds were fitted with empty padding outside the sprite. A second
  // registration in the sprite's clipped frame would make the safe wider.
  steps:{x0:0,x1:0,z0:0,z1:0,eaves:0},
  read:()=>({x0:4.625,x1:11.375,z0:4.25,z1:10.75,eaves:18}),
  parts(g){
    const {x0,z0,x1,z1,eaves}=g;
    const top=eaves+1.5,deck=eaves+.85;
    const dialRing=(z,r)=>Array.from({length:8},(_,i)=>{
      const angle=i*Math.PI/4;
      return [x0+2.5+1.2*r*Math.cos(angle),11.25-2.25*r*Math.sin(angle),z];
    });
    return [
      walls(g,'safe'),
      flare('roof-safe',x0,z0,x1,z1,eaves-.05,x0+.5,z0+.5,x1-.5,z1-.5,deck),
      // The dark run at (14,4), (12,5), (10,6) follows the z axis of the lid.
      {kind:'cells',name:'slot-rim',xs:[x0+.5,7.625,8.625,x1-.5],zs:[z0+.5,6.5,9.25,z1-.5],
        y0:deck,heights:[[top,top,top],[top,null,top],[top,top,top]]},
      {kind:'loft',name:'dial',rings:[dialRing(z1-.2,1),dialRing(z1+.12,1),dialRing(z1+.3,.9)]},
    ];
  },
});

function tornPaper(sprite,guide,width,height){
  const rgb=(image,x,y)=>{const i=(y*image.width+x)*4;return image.rgba[i]<<16|image.rgba[i+1]<<8|image.rgba[i+2];};
  const colours=new Set();
  for(let y=0;y<guide.height;y++)for(let x=0;x<guide.width;x++){
    const i=(y*guide.width+x)*4,[r,g,b,a]=guide.rgba.subarray(i,i+4);
    if(a>=250&&Math.max(r,g,b)-Math.min(r,g,b)>=21)colours.add(rgb(guide,x,y));
  }
  const [left,top]=sprite.meta.offset;
  const level=(x,z,far)=>{
    const px=Math.max(0,Math.min(sprite.width-1,Math.floor(2*(x-z)-left))),foot=x+z-top;
    let roof=0;
    for(let py=Math.max(0,Math.floor(foot-height));py<Math.min(sprite.height,foot);py++){
      const match=row=>row<sprite.height&&sprite.rgba[(row*sprite.width+px)*4+3]>=250&&colours.has(rgb(sprite,px,row));
      if(match(py)&&(match(py+1)||match(py+2)||match(py+3))){
        roof=Math.max(0,foot-py-.5);break;
      }
    }
    // The source shows the outer front surfaces. Retain an inferred return
    // inside the source skyline on the far edges.
    return far?Math.min(roof,height*.72):roof;
  };
  return [0,1,2,3].flatMap(edge=>{
    const alongX=edge<2,far=edge%2===1,limit=alongX?width:16,fixed=far?0:alongX?16:width;
    const lo=far?fixed:fixed-.35,hi=far?fixed+.35:fixed;
    return Array.from({length:limit},(_,i)=>{
      const read=n=>alongX?level(n,fixed,far):level(fixed,n,far);
      const a=Math.max(.25,read(i+.125)),b=Math.max(.25,read(i+.875)),y=Math.max(a,b);
      const p=alongX?closedBox('paper-'+edge+'-'+i,i,0,lo,i+1,y,hi):closedBox('paper-'+edge+'-'+i,lo,0,i,hi,y,i+1);
      return {...p,topAt:(x,z)=>a+(b-a)*((alongX?x:z)-i)};
    });
  });
}
for(const [id,wrapped,torn,wrappedPair,tornPair] of [
  [91,4627,4628],[92,4630,4631],[93,4633,4634],[94,4636,4637],[95,4639,4640],[96,4642,4643],[97,4645,4646],
  [98,4648,4649],[99,4651,4653,4652,4654],[101,4657,4658],[102,4660,4661],[103,4663,4664],
  [104,4666,4667],[105,4669,4670],[106,4672,4673],[108,4695,4696],
]){
  const trace=TRACES[id],width=wrappedPair?32:16;
  const sampling=[95,102,108].includes(id)?{uvDensity:6,samplePixelCells:true}:{};
  STATE_TRACES[wrapped]=toy(wrapped,{...sampling,of:id,pairedSprite:wrappedPair,phaseKind:'wrapped',
    read:offset=>({eaves:-offset[1]}),parts:g=>[closedBox('gift-wrap',0,0,0,width,g.eaves,16)],
  });
  STATE_TRACES[torn]=toy(torn,{...sampling,of:id,pairedSprite:tornPair,phaseKind:'unwrapped',guideSprite:wrapped,guidePair:wrappedPair,
    read(_offset,source,guide){
      return {paper:tornPaper(source,guide,width,-guide.meta.offset[1])};
    },
    parts(g){return [...trace.parts(trace.read()),...g.paper];},
  });
}

STATE_TRACES[4424]=arctic(4424,STATE_TRACES[4420]);
STATE_TRACES[4425]=arctic(4425,STATE_TRACES[4421]);
STATE_TRACES[4426]=TRACES[46];
STATE_TRACES[4432]=TRACES[48];
STATE_TRACES[4450]=TRACES[56];

function openFrame(part){
  return {...part,heights:part.heights.map(row=>row.map(h=>h===null?null:{h,top:false}))};
}
function platformWithPosts(sprite,of,read,columns){
  return {sprite,climate:1,of,read(offset){return {...read(offset),offset};},parts(g){
    const platform=closedBox('platform',g.x0,0,g.z0,g.x1,g.eaves,g.z1);
    const posts=columns.map(([pixel,top,foot,width],i)=>{
      const [x,,z]=atHeight(g.eaves,pixel,foot,g.offset),r=width/8;
      const low=Math.max(g.x0+r-x,g.z0+r-z),high=Math.min(g.x1-r-x,g.z1-r-z);
      const shift=Math.max(low,Math.min(high,0)),cx=x+shift,cz=z+shift;
      const height=above([cx,0,cz],pixel,top,g.offset)[1];
      return closedBox('post-'+i,cx-r,0,cz-r,cx+r,height,cz+r);
    });
    return [platform,...posts];
  }};
}

STATE_TRACES[4430]=arctic(4430,{
  of:48,steps:TRACES[48].steps,
  read(offset){const g=TRACES[48].read([offset[0],offset[1]-7]);return {...g,eaves:3,top:6.25};},
  parts(g){return [{kind:'l-mansard',name:'walls',...g,inset:1}];},
});
STATE_TRACES[4431]=arctic(4431,{
  of:48,steps:TRACES[48].steps,
  read(offset){const g=TRACES[48].read([offset[0],offset[1]-3]);return {...g,eaves:5.5,top:10.25};},
  parts(g){return [{kind:'l-mansard',name:'walls',...g,inset:1,openTop:true}];},
});

STATE_TRACES[4435]=arctic(4435,{
  of:50,steps:TRACES[50].steps,
  read(offset){const g=TRACES[50].read([offset[0],offset[1]-41]);return {...g,eaves:24,low:21};},
  parts(g){return [openFrame(TRACES[50].parts(g)[0])];},
});
STATE_TRACES[4436]=arctic(4436,{
  of:50,steps:TRACES[50].steps,read:TRACES[50].read,
  parts(g){return [openFrame(TRACES[50].parts(g)[0])];},
});

STATE_TRACES[4439]=platformWithPosts(4439,52,offset=>{
  const left=onGround(.5,47.5,offset),right=onGround(53.5,46.5,offset);
  return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],eaves:8};
},[[5,35.5,43.5,2],[10.5,20.5,37.5,1],[16,18.5,34.5,2],[21,2.5,24.5,2],[26,0.5,24.5,2],
  [31,12.5,26.5,2],[41.5,17.5,36.5,1],[47,20.5,39.5,2],[51.75,22.5,42.5,1.5]]);
const officePlatform=STATE_TRACES[4439].parts;
STATE_TRACES[4439].parts=g=>[...officePlatform(g),closedBox('machinery',5.25,g.eaves-.1,4.5,10,19,9)];
STATE_TRACES[4440]=arctic(4440,{...TRACES[52],of:52,read(offset){
  const g=TRACES[52].read([offset[0]-1,offset[1]]);
  return {...g,low:g.low-2,annex:g.annex-2};
}});

STATE_TRACES[4443]=platformWithPosts(4443,54,offset=>{
  const left=onGround(.5,27.5,offset),right=onGround(49.5,23.5,offset);
  return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],eaves:8};
},[[11.5,.5,15.5,2],[18.5,2.5,12.5,2],[30.5,1.5,10.5,2]]);
STATE_TRACES[4444]=arctic(4444,{
  of:54,steps:{cornice:.5},
  read(offset){
    const left=onGround(1.5,81.5,offset),right=onGround(51.5,78.5,offset);
    return {x0:left[0],x1:right[0],z0:right[2],z1:left[2],eaves:above(left,1.5,14.5,offset)[1],cornice:52};
  },
  parts(g){return [
    closedBox('walls',g.x0,0,g.z0,g.x1,g.eaves,g.z1),
    closedBox('cornice',g.x0-.3,g.cornice,g.z0-.3,g.x1+.3,g.cornice+3,g.z1+.3),
  ];},
});

STATE_TRACES[4448]=platformWithPosts(4448,56,offset=>{
  const g=TRACES[56].read([offset[0],offset[1]-10]);
  return {...g,eaves:2.5};
},[[8.5,5.5,9.5,1.5],[13.5,3.5,7.5,2],[21.5,.5,4.5,2.5]]);
STATE_TRACES[4449]=arctic(4449,{
  of:56,steps:TRACES[56].steps,
  read(offset){const g=TRACES[56].read([offset[0],offset[1]+1]);return {...g,xm:10.375,ridge:16.625,low:7.75};},
  parts(g){return [
    ...TRACES[56].parts(g).filter(p=>p.name!=='chimney').map(p=>p.kind==='gable'?{...p,h0:0,z1:p.z0+3.25,bottom:true}:p),
    closedBox('front-post',9.75,g.low-.1,9,10.5,16,9.75),
  ];},
});

STATE_TRACES[4460]=arctic(4460,{
  of:58,steps:{front:.5,split:.25},
  read(offset){const g=TRACES[58].read([offset[0],offset[1]-9]);return {...g,eaves:28,front:16};},
  parts(g){return [openFrame({kind:'cells',name:'walls',xs:[g.x0,g.x1],zs:[g.z0,g.split,g.z1],heights:[[g.eaves],[g.front]]})];},
});
STATE_TRACES[4464]=arctic(4464,{
  of:60,steps:{split:.25,wide:.25},
  read(offset){
    const front=onGround(31.5,43.5,offset),right=onGround(63.5,28.5,offset);
    return {x0:0,x1:front[0],z0:right[2],z1:front[2],split:7.25,wide:10.5,eaves:14};
  },
  parts(g){return [
    openFrame({kind:'cells',name:'walls',xs:[g.x0,g.split,g.x1],zs:[g.z0,g.wide,g.z1],heights:[[g.eaves,g.eaves],[null,g.eaves]]}),
    closedBox('entrance-foundation',2,0,13,4.25,1.25,16),
  ];},
});

/* ------------------------------------------------- alternate map appearances */
function office28Alternate(sprite,base=false){
  return {sprite,uvDensity:6,samplePixelCells:true,steps:{eaves:.5,podium:.5},read(){
    return base?{x0:3,x1:13.875,z0:.375,z1:14.375,eaves:22,podium:18.375,postHeight:3.5}
      :{x0:1.875,x1:14.75,z0:-1.5,z1:14.25,eaves:69,podium:22};
  },parts(g){
    const podium=closedBox('podium',2.5,0,0,13.5,g.podium,14.5);
    if(base){
      const side=Array.from({length:7},(_,i)=>i/6);
      const points=side.flatMap(t=>[[g.x0+.4,g.z0+.4+t*(g.z1-g.z0-.8)],[g.x1-.4,g.z0+.4+t*(g.z1-g.z0-.8)]]);
      for(const t of side.slice(1,-1))points.push([g.x0+.4+t*(g.x1-g.x0-.8),g.z0+.4],[g.x0+.4+t*(g.x1-g.x0-.8),g.z1-.4]);
      return [
        ring('foundation',g.x0,g.z0,g.x1,g.z1,.8,g.podium,5),
        ...points.map(([x,z],i)=>closedBox('starter-post-'+i,x-.35,g.podium-.05,z-.35,x+.35,
          i===0?g.eaves:g.podium+g.postHeight,z+.35)),
      ];
    }
    const tower=sprite===1549
      ?ring('tower',g.x0,g.z0,g.x1,g.z1,.65,g.eaves,g.podium,g.podium)
      :closedBox('tower',g.x0,g.podium,g.z0,g.x1,g.eaves,g.z1);
    return [podium,tower];
  }};
}

const offices29Alternate={sprite:1539,uvDensity:4,steps:{eaves:.5,crown:.5,wing:.5,ridge:.5,split:.25},read(){
  return {x0:0,x1:16,z0:0,z1:16,split:8,eaves:50,crown:61,wing:33,ridge:48};
},parts(g){
  return [
    {...closedBox('rear-block',g.x0,0,g.z0,g.x1,g.eaves,g.split),top:false},
    {kind:'frustum',name:'rear-mansard',x0:g.x0,z0:g.z0,x1:g.x1,z1:g.split,y0:g.eaves,
      X0:g.x0+1,Z0:g.z0+.75,X1:g.x1-1,Z1:g.split-.75,y1:g.crown},
    ...roofedBlock('street-wing',g.x0,g.split,g.x1,g.z1,g.wing,g.ridge,'z',(g.x0+g.x1)/2),
  ];
}};

function cottageAlternate(sprite,open=false){
  return arctic(sprite,{uvDensity:4,steps:{eaves:.5,ridge:.5},read(){
    return open?{x0:1.875,x1:12.5,z0:1,z1:6.625,eaves:9.5,ridge:14.5}
      :{x0:2.5,x1:12.125,z0:2.25,z1:6.625,eaves:11.75,ridge:15.25};
  },parts(g){
    const block=roofedBlock('cottage',g.x0,g.z0,g.x1,g.z1,g.eaves,g.ridge,'x',2.625);
    if(open)return [
      {...block[0],top:false},
      {...block[1],open:true},
      closedBox('frame-post',10.75,0,1.875,11.375,17.25,2.5),
    ];
    return [...block,closedBox('chimney',10.125,9,1.875,11.125,17.5,2.875)];
  }});
}

function smallGable(sprite,axis,shape,extras=()=>[]){
  return {sprite,uvDensity:4,steps:{middle:.25,hip:.25},read:()=>({...shape}),
    parts(g){return [...roofedBlock('house',g.x0,g.z0,g.x1,g.z1,g.eaves,g.ridge,axis,g.middle,g.hip??0),...extras(g)];}};
}
function cottageWithWing(sprite,axis,shape){
  return smallGable(sprite,axis,shape,g=>[closedBox('low-wing',...g.wing)]);
}
function cottageFrame(sprite,house,shape,foundation=false){
  return {sprite,uvDensity:4,read(){
    return {...house.read(),...shape};
  },parts(g){
    const walls=ring('walls',g.x0,g.z0,g.x1,g.z1,.65,g.eaves,foundation?.25:0);
    if(foundation)return [walls];
    const roof=house.parts(g).find(p=>p.kind==='gable');
    return [walls,{...roof,open:true},...house.parts(g).filter(p=>p.name==='low-wing').map(p=>({...p,top:false}))];
  }};
}
const town6=smallGable(1506,'z',{x0:5,x1:13.125,z0:2.25,z1:10.125,eaves:6.75,ridge:11,middle:7,hip:1,
  wing:[5.25,0,9,9.125,7.5,13.25],chimneyX:9.25,chimneyZ:4,chimneyTop:15},
  g=>[closedBox('return',...g.wing),closedBox('chimney',g.chimneyX,8,g.chimneyZ,g.chimneyX+1,g.chimneyTop,g.chimneyZ+1)]);
const cottage26B=cottageWithWing(1575,'z',{x0:1.75,x1:9.5,z0:2.25,z1:7,eaves:13.5,ridge:16.5,middle:2.125,hip:1.5,wing:[2,0,6.75,5,5.75,10.5]});
const cottage26C=cottageWithWing(1512,'z',{x0:-.625,x1:10.75,z0:1.75,z1:8.5,eaves:3.75,ridge:12,middle:2.5,hip:.25,wing:[3,0,6.25,8.25,10.75,12.125]});
const cottage26D=cottageWithWing(1518,'z',{x0:.125,x1:12.125,z0:2.375,z1:5.25,eaves:4.375,ridge:19.125,middle:6.75,hip:.5,wing:[4,0,1.625,8.75,13.5,9.75]});
const flats27B={sprite:1529,uvDensity:4,steps:{eaves:.5},read:()=>({x0:2.5,x1:11.875,z0:.25,z1:13.625,eaves:22.5}),parts(g){
  return [closedBox('walls',g.x0,0,g.z0,g.x1,g.eaves,g.z1),
    closedBox('roof-plant',g.x0+2,g.eaves-.25,g.z0+2,g.x0+5,g.eaves+3,g.z0+5)];
}};
const tropicalCottage=(sprite,axis,shape)=>tropic(sprite,{
  ...smallGable(sprite,axis,shape,g=>{
    const [x0,z0,x1,z1,high,low]=g.wing;
    return [{...closedBox('low-wing',x0,0,z0,x1,high,z1),
      topAt:x=>high+(low-high)*(x-x0)/(x1-x0)},
      closedBox('entry-block',...g.entry)];
  }),
  groundPixelCells:true,
  groundGrass:house81Grass(sprite===4599?36:35),
  rearPlasterSwatch:sprite===4599?[
    [28,10],[29,10],[30,10],[31,10],[32,10],[29,11],[31,11],[32,11],
    [29,12],[30,12],[31,12],[32,12],[28,13],[30,13],[31,13],[32,13],
  ]:[
    [23,11],[24,11],[23,12],[24,12],[27,12],[23,13],[25,13],[26,13],
    [27,13],[28,13],[29,13],[23,14],[25,14],[26,14],[27,14],[29,14],
  ],
});
export const ALTERNATE_HOUSE_TRACES={
  0:{1:{sprite:1425,uvDensity:4,groundContact:true,
    rearRoofSwatch:{face:'roof-rear-z0',source:'roof-rear-top',fill:['roof-rear-top','roof-rear-z0','roof-rear-z1'],
      accepts:(r,g,b)=>r<=132&&g>=16&&r-g>=16&&g-b>=12,pixels:[
      [30,6],[32,7],[34,8],[36,9],[31,7],[33,8],[36,10],[37,10],
      [32,8],[34,9],[36,10],[38,11],[34,9],[35,10],[37,11],[39,12],
    ]},
    read:()=>({x0:-.5,x1:16,z0:-.25,z1:15.375,split:7,eaves:34.125,crown:45.375}),parts(g){
    // At the right wall the plaster begins at column 46 of sprite 1425.
    // The red mansard projects just behind that joint over the lower wing.
    const join=g.z1-g.split,greyEaves=g.eaves-.625,redBack=join-.875;
    return [
      {...closedBox('walls-rear',g.x0,0,g.z0,g.x1,greyEaves,join),top:false},
      {kind:'frustum',name:'roof-rear',x0:g.x0,z0:g.z0,x1:g.x1,z1:join,y0:greyEaves,
        X0:g.x0,Z0:g.z0+2,X1:g.x1,Z1:join-2,y1:greyEaves+2.75},
      {...closedBox('brick-wing',g.x0,0,join,g.x1,g.eaves,g.z1),top:false},
      {kind:'frustum',name:'red-mansard',x0:g.x0,z0:redBack,x1:g.x1,z1:g.z1,y0:g.eaves,
        X0:g.x0+.9,Z0:redBack+.625,X1:g.x1-.9,Z1:g.z1-.65,y1:g.crown,bottom:true},
    ];
  }}},
  6:{2:town6},
  24:{
    1:smallGable(1494,'z',{x0:5,x1:9.25,z0:2.25,z1:11.75,eaves:12.5,ridge:16,middle:5.625,hip:.5}),
    2:smallGable(1488,'x',{x0:3.375,x1:10.875,z0:6.75,z1:12.25,eaves:10.75,ridge:20.5,middle:10.75,hip:.75}),
    3:smallGable(1490,'z',{x0:7.75,x1:12.625,z0:3.75,z1:11.75,eaves:10.5,ridge:18.625,middle:10.375}),
  },
  26:{1:cottage26B,2:cottage26C,3:cottage26D},
  27:{2:flats27B},
  28:{2:office28Alternate(1551)},
  29:{2:offices29Alternate},
  37:{2:arctic(1569,{...TRACES[25],uvDensity:4})},
  38:{2:arctic(4573,{...TRACES[25],uvDensity:4})},
  56:{2:cottageAlternate(4456)},
  57:{2:{...cottageAlternate(4457),priorFinishedSprite:4456}},
  81:{
    1:tropic(4598,{uvDensity:4,groundPixelCells:true,groundGrass:house81Grass(30,37),read:()=>({}),parts(){return [
      // The three roof colours in sprite 4598 belong to separate volumes.
      ...roofedBlock('blue',9.25,9.5,15,13.75,8.75,15,'z',10),
      ...roofedBlock('green',4.5,8.5,8.25,15.25,6.75,12.25,'x',10.125),
      ...roofedBlock('brown',9.25,2.75,16,6.25,6.5,11.5,'z',11),
    ];}}),
    2:tropicalCottage(4599,'z',{x0:4.5,x1:13.25,z0:2,z1:10,eaves:12.75,ridge:16.5,middle:8.75,
      wing:[6.25,10,11.375,14.25,8.25,4.5],entry:[13.125,0,4.125,15.625,5.125,6.875]}),
    3:tropicalCottage(4600,'x',{x0:4.75,x1:10.5,z0:3.5,z1:9.75,eaves:11.5,ridge:15,middle:5.25,
      wing:[8.5,9.75,13.75,14.25,8,3.75],entry:[10.375,0,7.75,13.5,4.75,9.625]}),
  },
};
for(const [base,frame,house,foundation,structure] of [
  [1502,1504,town6,{x0:5.25,x1:12.375,z0:1.25,z1:12.875,eaves:1.5},{x0:5.5,x1:12.5,z0:1.875,z1:13,eaves:5.125,ridge:9.5,middle:10.25}],
  [1571,1573,cottage26B,{x0:1.25,x1:9.125,z0:2,z1:9.25,eaves:1.5},{x0:1.25,x1:9.5,z0:2.25,z1:6.875,eaves:11.25,ridge:12.5,middle:8.875,hip:0,wing:[2.25,0,6.75,5,6.5,10.5]}],
  [1508,1510,cottage26C,{x0:3.125,x1:10.75,z0:3,z1:12.25,eaves:2.5},{x0:3.5,x1:8.125,z0:4,z1:12.25,eaves:10.5,ridge:18.5,middle:6.25,wing:[4.5,0,1.75,10.75,5.75,8.75]}],
  [1514,1516,cottage26D,{x0:3.875,x1:11,z0:1.5,z1:9.5,eaves:1.5},{x0:3.5,x1:8.75,z0:1.5,z1:10,eaves:10,ridge:13.5,middle:5.75}],
]){
  STATE_TRACES[base]=cottageFrame(base,house,foundation,true);
  STATE_TRACES[frame]=cottageFrame(frame,house,structure);
}
STATE_TRACES[1525]={sprite:1525,read:()=>({x0:3.25,x1:12.5,z0:1.25,z1:13.75}),parts:g=>[ring('foundation',g.x0,g.z0,g.x1,g.z1,.6,2.5,.25)]};
STATE_TRACES[1527]={sprite:1527,uvDensity:4,read:()=>({x0:2.75,x1:12,z0:.5,z1:13.75,eaves:23}),parts:g=>[ring('walls',g.x0,g.z0,g.x1,g.z1,.7,g.eaves,0)]};
STATE_TRACES[1547]=office28Alternate(1547,true);
STATE_TRACES[1549]=office28Alternate(1549);
STATE_TRACES[4454]=platformWithPosts(4454,56,()=>({x0:1.375,x1:12.375,z0:1,z1:6.625,eaves:1.5}),
  [[8,.5,6.5,1.5],[24,7.5,13.5,1.5]]);
STATE_TRACES[4455]=cottageAlternate(4455,true);
STATE_TRACES[4456]=ALTERNATE_HOUSE_TRACES[56][2];

/* ------------------------------------------------------------------ snapping */
// A hand-drawn sprite is not a consistent projection: its edges disagree with
// each other by up to a pixel (the left wall is 12 px tall, the eave line says
// 11). Snapping lets each read value move by at most half a pixel so the solid
// sits on the drawing's own compromise. The topology never changes here; this
// is registration, not fitting.
export function snap(g,trace,want,frame,limit=1,exclude=null){
  // Horizontal values move by a quarter unit (half a pixel), vertical by half a
  // unit (one row); a trace may add its own values with trace.steps.
  const STEP={x0:0.25,x1:0.25,z0:0.25,z1:0.25,xm:0.25,zm:0.25,h0:0.25,eaves:0.5,ridge:0.5,back:0.5,...(trace.steps??{})};
  const keys=Object.keys(STEP).filter(k=>typeof g[k]==='number');
  const score=v=>{
    const mask=maskOf(build(trace.parts(v)),frame);
    if(exclude)for(let i=0;i<mask.length;i++)if(exclude[i])mask[i]=0;
    return iou(want,mask);
  };
  let best={...g},bestScore=score(best),moved=true;
  const origin={...g};
  while(moved){
    moved=false;
    for(const k of keys)for(const dir of [-1,1]){
      const v={...best,[k]:best[k]+dir*STEP[k]};
      if(Math.abs(v[k]-origin[k])>limit*STEP[k]+1e-9)continue;
      const sc=score(v);
      if(sc>bestScore+1e-9){best=v;bestScore=sc;moved=true;}
    }
  }
  return {geometry:best,iou:bestScore};
}

/* ------------------------------------------------------------------- main */
if(import.meta.url===`file://${process.argv[1]}`){
  const SCALE=6,report=[];
  const only=process.argv.slice(2).map(Number);
  const jobs=[...Object.entries(TRACES).map(([k,t])=>({key:+k,label:`ROOT ${k}`,trace:t,state:false})),
    ...Object.entries(STATE_TRACES).map(([k,t])=>({key:+k,label:`STATE OF ${t.of}`,trace:t,state:true}))];
  for(const {key,label,trace,state} of jobs){
    const rootId=state?`s${key}`:String(key);
    if(only.length&&!only.includes(key))continue;
    const meta=sprites.get(trace.sprite);
    const image=decodePNG(fs.readFileSync(path.join(exportRoot,meta.file)));
    const sprite={...image,id:trace.sprite};
    const wantRaw=new Uint8Array(sprite.width*sprite.height);
    for(let i=0;i<wantRaw.length;i++)wantRaw[i]=sprite.rgba[i*4+3]>=250?1:0;
    // holes:'ground' says the enclosed transparent pixels are bare ground seen
    // inside a ring, not openings in faces: the raw mask is the silhouette then.
    const want=trace.holes==='ground'?wantRaw:closedMask(wantRaw,sprite.width,sprite.height);
    const openings=1-wantRaw.reduce((a,b)=>a+b,0)/want.reduce((a,b)=>a+b,0);
    const offset=meta.offset;
    const read=trace.read(offset);
    const frame0={left:offset[0],top:offset[1],width:sprite.width,height:sprite.height};
    const readFit=iou(want,maskOf(build(trace.parts(read)),frame0));
    const snapped=snap(read,trace,want,frame0);
    const g=withPosts(trace,snapped.geometry,want,frame0);
    const quads=build(trace.parts(g));
    // The frame is the sprite's own: no alignment search. A nudge search is run
    // only to report how far the trace is from the drawing's registration.
    const frame={left:offset[0],top:offset[1],width:sprite.width,height:sprite.height};
    const front=maskOf(quads,frame);
    const fit=iou(want,front);
    let nudged={iou:fit,dx:0,dy:0};
    for(let dx=-2;dx<=2;dx++)for(let dy=-2;dy<=2;dy++){
      const v=iou(want,maskOf(quads,{...frame,left:frame.left-dx,top:frame.top-dy}));
      if(v>nudged.iou)nudged={iou:v,dx,dy};
    }
    // Faces: real pixels on what the drawing shows, the opposite's mirror elsewhere.
    const skins=new Map();
    for(const q of quads){q.seen=authentic(q.normal);if(q.seen)skins.set(q.kind,fillTexture(skinVisible(q,quads,sprite,frame,trace.holes==='ground'?null:want)));}
    let borrowed=0;
    for(const q of quads){
      if(q.seen){q.texture=skins.get(q.kind);continue;}
      q.texture=borrowSkin(q,quads,skins).texture;borrowed++;
    }
    // Sheet: original | trace mask over drawing (green both, red drawing only, blue trace only) | four yaws | borrowed marked
    const flat=blank(sprite.width,sprite.height);
    const diff=blank(sprite.width,sprite.height);
    for(let i=0;i<want.length;i++){
      if(wantRaw[i]){flat.rgba.set(sprite.rgba.subarray(i*4,i*4+3),i*4);}
      const c=want[i]&&front[i]?[120,190,120]:want[i]?[220,70,70]:front[i]?[70,90,220]:null;
      if(c)diff.rgba.set(c,i*4);
    }
    // The other three yaws have no drawing to compare against (OpenGFX has one
    // view per house), so "fully 3D" is checked on the solid itself:
    //   watertight  every directed edge has exactly one reverse partner, so the
    //               faces close a volume with no open side and no missing face;
    //   half_turn   silhouette at 180 degrees against yaw 0 (no mirror: a solid
    //               turned half round shows the same outline when it is centrally
    //               symmetric, which a house of box, roof and chimney nearly is).
    // Neither says "it matches the original"; nothing can, for a side nobody drew.
    const tileFrame=frameOf(quads,16,16);
    const vkey=c=>c.map(v=>v.toFixed(3)).join(',');
    const edges=new Map();
    for(const q of quads)for(let i=0;i<q.corners.length;i++){
      if(q.sheet)continue;
      const a=vkey(q.corners[i]),b=vkey(q.corners[(i+1)%q.corners.length]);
      edges.set(`${a}>${b}`,(edges.get(`${a}>${b}`)??0)+1);
    }
    let unpaired=0;
    for(const [e,n] of edges){const [a,b]=e.split('>');if(n!==1||edges.get(`${b}>${a}`)!==1)unpaired++;}
    const fx=Math.min(...quads.flatMap(q=>q.corners.map(c=>c[0]))),fz=Math.min(...quads.flatMap(q=>q.corners.map(c=>c[2])));
    const fw=Math.max(...quads.flatMap(q=>q.corners.map(c=>c[0])))-fx,fd=Math.max(...quads.flatMap(q=>q.corners.map(c=>c[2])))-fz;
    const centred=quads.map(q=>({corners:q.corners.map(c=>[c[0]-fx,c[1],c[2]-fz])}));
    const selfFrame=frameOf(centred,fw,fd);
    const turned=[0,1,2,3].map(a=>maskOf(centred.map(q=>({corners:q.corners.map(c=>turn(c,a,fw,fd))})),selfFrame));
    const selfCheck={watertight:unpaired===0,unpaired_edges:unpaired,sheets:quads.filter(q=>q.sheet).length,
      half_turn:+iou(turned[0],turned[2]).toFixed(4),quarter_turns:+iou(turned[1],turned[3]).toFixed(4)};
    const views=[0,1,2,3].map(a=>enlarge(render(quads,tileFrame,{azimuth:a,w:16,d:16}),SCALE));
    const marks=[0,1,2,3].map(a=>enlarge(render(quads,tileFrame,{azimuth:a,w:16,d:16,mark:true}),SCALE));
    const cells=[enlarge(flat,SCALE),enlarge(diff,SCALE),...views,...marks];
    const gap=12,label=18,height=Math.max(...cells.map(c=>c.height));
    const row=blank(cells.reduce((n,c)=>n+c.width+gap,0)-gap+16,height+label+8);
    let at=8;for(const c of cells){paste(row,c,at,label+height-c.height);at+=c.width+gap;}
    const tri=quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0);
    text(row,`${label} SPRITE ${trace.sprite} READ ${readFit.toFixed(4)} SNAPPED ${fit.toFixed(4)} NUDGE ${nudged.dx}/${nudged.dy} ${nudged.iou.toFixed(4)} TRI ${tri} BORROWED ${borrowed}/${quads.length}${openings>0.001?` OPEN ${(openings*100).toFixed(1)}%`:''}`,8,4,2);
    fs.writeFileSync(path.join(out,`${state?rootId:String(rootId).padStart(3,'0')}-trace.png`),encodePNG(row));
    const r=v=>Array.isArray(v)?v.map(r):typeof v==='number'?+v.toFixed(3):v;
    report.push({root:state?null:key,state_of:state?trace.of:undefined,sprite:trace.sprite,offset,fit_read:+readFit.toFixed(4),fit_snapped:+fit.toFixed(4),
      silhouette:'closed',openings:+openings.toFixed(4),best_nudge:nudged,
      moved:Object.fromEntries(Object.keys(g).filter(k=>typeof g[k]==='number'&&g[k]!==read[k]).map(k=>[k,[+read[k].toFixed(3),+g[k].toFixed(3)]])),
      geometry:{...Object.fromEntries(Object.entries(g).filter(([,v])=>typeof v==='number').map(([k,v])=>[k,r(v)])),...(g.chimney?{chimney:r(Object.values(g.chimney))}:{})},
      points:Object.fromEntries(Object.entries(g.points).map(([k,v])=>[k,r(v)])),
      posts:g.posts?.length??0,self_consistency:selfCheck,triangles:tri,faces:quads.length,borrowed});
  }
  const reportFile=path.join(out,'trace-report.json');
  const previous=only.length&&fs.existsSync(reportFile)?JSON.parse(fs.readFileSync(reportFile,'utf8')).filter(r=>!only.includes(r.root??r.sprite)):[];
  fs.writeFileSync(reportFile,JSON.stringify([...previous,...report].sort((a,b)=>(a.root??a.state_of)-(b.root??b.state_of)||a.sprite-b.sprite),null,2)+'\n');
  console.log(JSON.stringify(report,null,1));
}
