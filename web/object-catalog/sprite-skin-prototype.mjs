// GPL-2.0-only. Prototype: the drawing is the surface, the box is the shape.
//
// An isometric house sprite shows exactly two perpendicular walls and the roof.
// A box has four walls, and the two it does not show are the opposites of the
// two it does. So one sprite carries almost everything a box needs — the thing
// photogrammetry needs dozens of photographs for, because the sought shape here
// is a prism, not a statue.
//
// The work is de-shearing: each face of the authored mass projects to a
// parallelogram in the sprite; that parallelogram is mapped back to a rectangle
// and becomes that face's texture. At yaw 0 the result is the original pixels.
// The two faces the artist never drew carry their opposite's pixels, mirrored,
// and the sheet marks them so nobody mistakes them for source material.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG} from './png-rgba.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const exportRoot=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
const art=JSON.parse(fs.readFileSync(path.join(root,'assets/world3d/v2/structures/towns.vox.json'),'utf8'));
const sprites=new Map(JSON.parse(fs.readFileSync(path.join(exportRoot,'sprites.json'),'utf8')).map(s=>[s.id,s]));
const out=path.join(root,'build/v2/SPRITE-SKIN-20261108');
fs.mkdirSync(out,{recursive:true});

/* --------------------------------------------------------------- projection */
// Identical to the game's own: OpenTTD RemapCoords(x,y,z) = ((y-x)*2, y+x-z),
// with its x being our z and its y our x. One unit is a sixteenth of a tile in
// x and z and a thirty-second in y, which is what the native draw box uses.
export const project=([x,y,z])=>[(x-z)*2,x+z-y];
// The ray toward the camera. A face is in the drawing only if it faces this.
export const SEEN=[1,1,1];
export const faceNormal=(a,b,c)=>{
  const u=[b[0]-a[0],(b[1]-a[1])/2,b[2]-a[2]],v=[c[0]-a[0],(c[1]-a[1])/2,c[2]-a[2]];
  const n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
  const l=Math.hypot(...n)||1;return n.map(k=>k/l);
};
export const authentic=n=>n[0]*SEEN[0]+n[1]*SEEN[1]+n[2]*SEEN[2]>1e-6;

/* ------------------------------------------------------------------ the mass */
//
// Walls and a pitched roof, the two volumes every one of these houses is made
// of. Each face is a quad with an origin and two edges, which is what makes the
// de-shear a plain affine map.

function mass({w,d,eaves,ridge,overhang,x0,z0}){
  const x1=x0+w,z1=z0+d,quads=[];
  const add=(a,b,c,dd,kind)=>quads.push({corners:[a,b,c,dd],kind});
  // Walls, each read as origin a, u along a->b, v along a->d.
  add([x1,0,z0],[x0,0,z0],[x0,eaves,z0],[x1,eaves,z0],'wall-z0');
  add([x0,0,z1],[x1,0,z1],[x1,eaves,z1],[x0,eaves,z1],'wall-z1');
  add([x0,0,z0],[x0,0,z1],[x0,eaves,z1],[x0,eaves,z0],'wall-x0');
  add([x1,0,z1],[x1,0,z0],[x1,eaves,z0],[x1,eaves,z1],'wall-x1');
  // A gable along the longer side, with its overhang, and the two gable walls.
  const alongX=w>=d,a0=x0-overhang,a1=x1+overhang,b0=z0-overhang,b1=z1+overhang;
  if(alongX){
    const m=(z0+z1)/2;
    add([a1,eaves,b0],[a0,eaves,b0],[a0,ridge,m],[a1,ridge,m],'roof-z0');
    add([a0,eaves,b1],[a1,eaves,b1],[a1,ridge,m],[a0,ridge,m],'roof-z1');
    quads.push({corners:[[x0,eaves,z0],[x0,eaves,z1],[x0,ridge,m]],kind:'gable-x0'});
    quads.push({corners:[[x1,eaves,z1],[x1,eaves,z0],[x1,ridge,m]],kind:'gable-x1'});
  }else{
    const m=(x0+x1)/2;
    add([a0,eaves,b0],[a0,eaves,b1],[m,ridge,b1],[m,ridge,b0],'roof-x0');
    add([a1,eaves,b1],[a1,eaves,b0],[m,ridge,b0],[m,ridge,b1],'roof-x1');
    quads.push({corners:[[x1,eaves,z0],[x0,eaves,z0],[m,ridge,z0]],kind:'gable-z0'});
    quads.push({corners:[[x0,eaves,z1],[x1,eaves,z1],[m,ridge,z1]],kind:'gable-z1'});
  }
  for(const q of quads)q.normal=faceNormal(q.corners[0],q.corners[1],q.corners[2]);
  return quads;
}

export const OPPOSITE={'wall-z0':'wall-z1','wall-z1':'wall-z0','wall-x0':'wall-x1','wall-x1':'wall-x0',
  'roof-z0':'roof-z1','roof-z1':'roof-z0','roof-x0':'roof-x1','roof-x1':'roof-x0',
  'gable-x0':'gable-x1','gable-x1':'gable-x0','gable-z0':'gable-z1','gable-z1':'gable-z0'};

/* --------------------------------------------------------------- silhouettes */

function silhouette(quads,frame){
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
        if(w0<0||w1<0||1-w0-w1<0)continue;
        const sx=x-frame.left,sy=y-frame.top;
        if(sx>=0&&sy>=0&&sx<frame.width&&sy<frame.height)mask[sy*frame.width+sx]=1;
      }
    }
  }
  return mask;
}

/* ---------------------------------------------------------------- the search */
//
// The mass is fitted to the drawing's own silhouette, inside the native box.
// This is not carving: the result is a box and a roof whichever way it lands,
// so it is a building from every yaw. Only its proportions come from the picture.

function fit(sprite,native){
  const {width,height,rgba}=sprite;
  const want=new Uint8Array(width*height);
  for(let i=0;i<width*height;i++)want[i]=rgba[i*4+3]>=250?1:0;
  const h=native.h;
  let best=null;
  for(const w of [6,8,10,12,14,16].filter(v=>v<=native.w))
  for(const d of [6,8,10,12,14,16].filter(v=>v<=native.d))
  for(let e=0.25;e<=0.8001;e+=0.05)
  for(const overhang of [0,1,2]){
    const eaves=Math.round(h*e);
    if(eaves<2||eaves>=h)continue;
    const geometry={w,d,eaves,ridge:h,overhang,
      x0:native.x0+(native.w-w)/2,z0:native.z0+(native.d-d)/2};
    const quads=mass(geometry);
    let left=Infinity,top=Infinity,right=-Infinity,bottom=-Infinity;
    for(const q of quads)for(const c of q.corners){
      const [x,y]=project(c);
      left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);
    }
    for(let ox=-2;ox<=2;ox++)for(let oy=-2;oy<=2;oy++){
      // Align the drawing and the mass by their own extents, then nudge.
      const frame={left:Math.floor(left)-ox,top:Math.floor(top)-oy,width,height};
      const got=silhouette(quads,frame);
      let both=0,either=0;
      for(let i=0;i<want.length;i++){if(want[i]&&got[i])both++;if(want[i]||got[i])either++;}
      const iou=either?both/either:0;
      if(!best||iou>best.iou)best={iou:Number(iou.toFixed(4)),geometry,frame,quads};
    }
  }
  return best;
}

/* ------------------------------------------------------------- the de-shear */
//
// For one face: walk its own rectangle, map each texel to the point it is on
// the face, project that point into the sprite, take the pixel. The parallelogram
// the artist drew becomes a flat rectangle.

const K=2; // texels per unit, so nothing the artist drew is thrown away

export function skin(quad,sprite,frame){
  const [a,b,c]=quad.corners;
  const e1=[b[0]-a[0],b[1]-a[1],b[2]-a[2]];
  const e2=[c[0]-b[0],c[1]-b[1],c[2]-b[2]];
  const len=v=>Math.hypot(v[0],v[1]/2,v[2]);
  const tw=Math.max(1,Math.round(len(e1)*K)),th=Math.max(1,Math.round(len(e2)*K));
  const rgba=Buffer.alloc(tw*th*4);
  let painted=0;
  for(let ty=0;ty<th;ty++)for(let tx=0;tx<tw;tx++){
    const u=(tx+0.5)/tw,v=(ty+0.5)/th;
    const point=[0,1,2].map(k=>a[k]+e1[k]*u+e2[k]*v);
    const [sx,sy]=project(point);
    const px=Math.round(sx-frame.left),py=Math.round(sy-frame.top);
    const at=(ty*tw+tx)*4;
    if(px<0||py<0||px>=sprite.width||py>=sprite.height)continue;
    const src=(py*sprite.width+px)*4;
    if(sprite.rgba[src+3]<250)continue;
    rgba.set(sprite.rgba.subarray(src,src+3),at);rgba[at+3]=255;painted++;
  }
  return {width:tw,height:th,rgba,coverage:painted/(tw*th)};
}

/** Fill the gaps a face's own pixels left, so no hole shows at another yaw. */
export function mend(texture){
  const {width,height,rgba}=texture;
  for(let pass=0;pass<4;pass++){
    const copy=Buffer.from(rgba);
    for(let y=0;y<height;y++)for(let x=0;x<width;x++){
      const at=(y*width+x)*4;
      if(copy[at+3]>=250)continue;
      let r=0,g=0,b=0,n=0;
      for(const [dx,dy] of [[1,0],[-1,0],[0,1],[0,-1]]){
        const nx=x+dx,ny=y+dy;
        if(nx<0||ny<0||nx>=width||ny>=height)continue;
        const s=(ny*width+nx)*4;
        if(copy[s+3]<250)continue;
        r+=copy[s];g+=copy[s+1];b+=copy[s+2];n++;
      }
      if(!n)continue;
      rgba[at]=Math.round(r/n);rgba[at+1]=Math.round(g/n);rgba[at+2]=Math.round(b/n);rgba[at+3]=255;
    }
  }
  return texture;
}

export const mirror=({width,height,rgba})=>{
  const out=Buffer.alloc(width*height*4);
  for(let y=0;y<height;y++)for(let x=0;x<width;x++)
    rgba.copy(out,(y*width+x)*4,(y*width+(width-1-x))*4,(y*width+(width-1-x))*4+4);
  return {width,height,rgba:out};
};

/* ------------------------------------------------------------------ rendering */

export const BACKGROUND=[236,234,228];
export const blank=(width,height)=>{
  const rgba=Buffer.alloc(width*height*4);
  for(let i=0;i<width*height;i++){rgba.set(BACKGROUND,i*4);rgba[i*4+3]=255;}
  return {width,height,rgba};
};
export const turn=([x,y,z],a,w,d)=>{
  const u=x-w/2,v=z-d/2;
  switch(((a%4)+4)%4){
    case 1:return [d/2+v,y,w/2-u];
    case 2:return [w/2-u,y,d/2-v];
    case 3:return [d/2-v,y,w/2+u];
    default:return [x,y,z];
  }
};
export const turnNormal=([x,y,z],a)=>{
  switch(((a%4)+4)%4){
    case 1:return [z,y,-x];case 2:return [-x,y,-z];case 3:return [-z,y,x];default:return [x,y,z];
  }
};

export function frameOf(quads,w,d){
  let left=Infinity,top=Infinity,right=-Infinity,bottom=-Infinity;
  for(const a of [0,1,2,3])for(const q of quads)for(const c of q.corners){
    const [x,y]=project(turn(c,a,w,d));
    left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);
  }
  const pad=2;
  return {left:Math.floor(left)-pad,top:Math.floor(top)-pad,
    width:Math.ceil(right-left)+pad*2,height:Math.ceil(bottom-top)+pad*2};
}

/**
 * Unlit, on purpose. The sprite already has the artist's light baked into its
 * pixels; lighting the box again would shade everything twice.
 */
export function render(quads,frame,{azimuth,w,d,mark=false}){
  const image=blank(frame.width,frame.height);
  const depth=new Float64Array(frame.width*frame.height).fill(-Infinity);
  for(const q of quads){
    const n=turnNormal(q.normal,azimuth);
    if(n[0]+n[1]+n[2]<=1e-6)continue;
    const points=q.corners.map(c=>turn(c,azimuth,w,d));
    const screen=points.map(p=>{const [x,y]=project(p);return [x-frame.left,y-frame.top,p[0]+p[2]+2*p[1]];});
    const uv=q.corners.length===4?[[0,0],[1,0],[1,1],[0,1]]:[[0,0],[1,0],[0.5,1]];
    const tris=q.corners.length===4?[[0,1,2],[0,2,3]]:[[0,1,2]];
    for(const t of tris){
      const p=t.map(i=>screen[i]),c=t.map(i=>uv[i]);
      const area=(p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(p[1][1]-p[0][1]);
      if(Math.abs(area)<1e-9)continue;
      const x0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[0])))),x1=Math.min(frame.width-1,Math.ceil(Math.max(...p.map(v=>v[0]))));
      const y0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[1])))),y1=Math.min(frame.height-1,Math.ceil(Math.max(...p.map(v=>v[1]))));
      for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++){
        const px=x+0.5,py=y+0.5;
        const w0=((p[1][0]-px)*(p[2][1]-py)-(p[2][0]-px)*(p[1][1]-py))/area;
        const w1=((p[2][0]-px)*(p[0][1]-py)-(p[0][0]-px)*(p[2][1]-py))/area;
        const w2=1-w0-w1;
        if(w0<-1e-9||w1<-1e-9||w2<-1e-9)continue;
        const z=w0*p[0][2]+w1*p[1][2]+w2*p[2][2],at=y*frame.width+x;
        if(z<=depth[at])continue;
        const u=w0*c[0][0]+w1*c[1][0]+w2*c[2][0],v=w0*c[0][1]+w1*c[1][1]+w2*c[2][1];
        const tex=q.texture;
        const tx=Math.max(0,Math.min(tex.width-1,Math.floor(u*tex.width)));
        const ty=Math.max(0,Math.min(tex.height-1,Math.floor(v*tex.height)));
        const src=(ty*tex.width+tx)*4;
        if(tex.rgba[src+3]<250)continue;
        depth[at]=z;
        if(mark&&!q.seen){
          // Magenta where no artist ever drew this side.
          image.rgba[at*4]=Math.round(tex.rgba[src]*0.45+255*0.55);
          image.rgba[at*4+1]=Math.round(tex.rgba[src+1]*0.45);
          image.rgba[at*4+2]=Math.round(tex.rgba[src+2]*0.45+255*0.55);
        }else image.rgba.set(tex.rgba.subarray(src,src+3),at*4);
        image.rgba[at*4+3]=255;
      }
    }
  }
  return image;
}

export const enlarge=({width,height,rgba},scale)=>{
  const w=width*scale,h=height*scale,out=Buffer.alloc(w*h*4);
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const s=(Math.floor(y/scale)*width+Math.floor(x/scale))*4;rgba.copy(out,(y*w+x)*4,s,s+4);
  }
  return {width:w,height:h,rgba:out};
};
export const paste=(target,image,atX,atY)=>{
  for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
    const px=atX+x,py=atY+y;
    if(px<0||py<0||px>=target.width||py>=target.height)continue;
    const s=(y*image.width+x)*4;image.rgba.copy(target.rgba,(py*target.width+px)*4,s,s+4);
  }
};
export const GLYPHS={A:'###|#.#|###|#.#|#.#',B:'##.|#.#|##.|#.#|###',C:'###|#..|#..|#..|###',D:'##.|#.#|#.#|#.#|##.',
 E:'###|#..|##.|#..|###',F:'###|#..|##.|#..|#..',G:'###|#..|#.#|#.#|###',H:'#.#|#.#|###|#.#|#.#',
 I:'###|.#.|.#.|.#.|###',J:'###|..#|..#|#.#|###',K:'#.#|#.#|##.|#.#|#.#',L:'#..|#..|#..|#..|###',
 M:'#.#|###|###|#.#|#.#',N:'##.|#.#|#.#|#.#|#.#',O:'###|#.#|#.#|#.#|###',P:'###|#.#|###|#..|#..',
 Q:'###|#.#|###|..#|..#',R:'###|#.#|##.|#.#|#.#',S:'###|#..|###|..#|###',T:'###|.#.|.#.|.#.|.#.',
 U:'#.#|#.#|#.#|#.#|###',V:'#.#|#.#|#.#|#.#|.#.',W:'#.#|#.#|###|###|#.#',X:'#.#|#.#|.#.|#.#|#.#',
 Y:'#.#|#.#|###|.#.|.#.',Z:'###|..#|.#.|#..|###',0:'###|#.#|#.#|#.#|###',1:'.#.|.#.|.#.|.#.|.#.',
 2:'###|..#|###|#..|###',3:'###|..#|###|..#|###',4:'#.#|#.#|###|..#|..#',5:'###|#..|###|..#|###',
 6:'###|#..|###|#.#|###',7:'###|..#|..#|..#|..#',8:'###|#.#|###|#.#|###',9:'###|#.#|###|..#|###',
 '-':'...|...|###|...|...',' ':'...|...|...|...|...','.':'...|...|...|...|.#.',
 '/':'..#|..#|.#.|#..|#..',':':'...|.#.|...|.#.|...','%':'#.#|..#|.#.|#..|#.#'};
export function text(image,string,atX,atY,scale=2,ink=[70,74,78]){
  let x=atX;
  for(const ch of string.toUpperCase()){
    const glyph=GLYPHS[ch]??GLYPHS[' '];
    glyph.split('|').forEach((row,ry)=>[...row].forEach((cell,rx)=>{
      if(cell!=='#')return;
      for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++){
        const px=x+rx*scale+dx,py=atY+ry*scale+dy;
        if(px<0||py<0||px>=image.width||py>=image.height)continue;
        image.rgba.set(ink,(py*image.width+px)*4);image.rgba[(py*image.width+px)*4+3]=255;
      }
    }));
    x+=4*scale;
  }
}

/* ----------------------------------------------------------------------- main */
if(import.meta.url===`file://${process.argv[1]}`){


const ROOTS=[25,24,37,13,60];
const SCALE=4,report=[],rows=[];

for(const id of ROOTS){
  const house=art.houses.find(h=>h.id===id);
  const [dx,dz,sx,sz,h]=house.draws[3];
  const meta=sprites.get(house.draws[3][6]);
  const image=decodePNG(fs.readFileSync(path.join(exportRoot,meta.file)));
  const sprite={...image,id:house.draws[3][6]};
  const native={x0:dx,z0:dz,w:sx,d:sz,h};

  const best=fit(sprite,native);
  const quads=best.quads;
  // Each face takes its pixels from the drawing; the unseen ones borrow their
  // opposite's, mirrored, and are recorded as borrowed.
  const skins=new Map();
  for(const q of quads){
    q.seen=authentic(q.normal);
    if(q.seen)skins.set(q.kind,mend(skin(q,sprite,best.frame)));
  }
  let borrowed=0;
  for(const q of quads){
    if(q.seen){q.texture=skins.get(q.kind);continue;}
    const from=skins.get(OPPOSITE[q.kind]);
    q.texture=from?mirror(from):{width:1,height:1,rgba:Buffer.from([150,150,150,255])};
    borrowed++;
  }

  const frame=frameOf(quads,native.w,native.d);
  const views=[0,1,2,3].map(a=>enlarge(render(quads,frame,{azimuth:a,w:native.w,d:native.d}),SCALE));
  const marks=[0,1,2,3].map(a=>enlarge(render(quads,frame,{azimuth:a,w:native.w,d:native.d,mark:true}),SCALE));

  const flat=blank(sprite.width,sprite.height);
  for(let i=0;i<sprite.width*sprite.height;i++)
    if(sprite.rgba[i*4+3]>=250){flat.rgba.set(sprite.rgba.subarray(i*4,i*4+3),i*4);flat.rgba[i*4+3]=255;}
  const original=enlarge(flat,SCALE);

  const gap=10,label=16;
  const cells=[original,...views,...marks];
  const height=Math.max(...cells.map(c=>c.height));
  const row=blank(cells.reduce((n,c)=>n+c.width+gap,0)-gap,height+label);
  let at=0;
  for(const cell of cells){paste(row,cell,at,label+height-cell.height);at+=cell.width+gap;}
  const g=best.geometry;
  text(row,`ROOT ${id} SPRITE ${sprite.id} FIT ${best.iou} BOX ${g.w}X${g.d}X${h} EAVES ${g.eaves} OVERHANG ${g.overhang} BORROWED ${borrowed}/${quads.length}`,0,4,2);
  rows.push(row);
  fs.writeFileSync(path.join(out,`${String(id).padStart(3,'0')}-skin.png`),encodePNG(row));
  report.push({root:id,sprite:sprite.id,silhouette_iou:best.iou,geometry:g,native_height:h,
    faces:quads.length,faces_from_drawing:quads.length-borrowed,faces_borrowed:borrowed,
    triangles:quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0)});
}

const gap=12;
const sheet=blank(Math.max(...rows.map(r=>r.width))+16,rows.reduce((n,r)=>n+r.height+gap,0)+30);
text(sheet,'SPRITE SKIN PROTOTYPE - ORIGINAL - FOUR YAWS - SAME FOUR WITH BORROWED SIDES IN MAGENTA',8,6,2);
let at=22;
for(const row of rows){paste(sheet,row,8,at);at+=row.height+gap;}
fs.writeFileSync(path.join(out,'skin-sheet.png'),encodePNG(sheet));
fs.writeFileSync(path.join(out,'report.json'),JSON.stringify({scale:SCALE,texels_per_unit:K,rows:report},null,2)+'\n');
console.table(report.map(r=>({root:r.root,iou:r.silhouette_iou,box:`${r.geometry.w}x${r.geometry.d}x${r.native_height}`,
  eaves:r.geometry.eaves,over:r.geometry.overhang,tri:r.triangles,drawn:r.faces_from_drawing,borrowed:r.faces_borrowed})));
console.log(`sheet ${sheet.width}x${sheet.height} -> ${out}/skin-sheet.png`);
}
