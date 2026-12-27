// GPL-2.0-only. Fitting the mass hard, and saying honestly what each yaw is worth.
//
// The target is a silhouette match of 0.975 against the original drawing. That
// number exists only for yaw 0, because OpenGFX has exactly one drawing of each
// house and the game's camera never turns. (The four "orientations" in the draw
// table are four different buildings, not four views of one.) So this tool
// reports three numbers instead of one:
//
//   fit        silhouette against the drawing, at the one yaw that has a drawing
//   half_turn  the model's own silhouette at 180 degrees against yaw 0 mirrored
//              — a solid keeps this near 1, a carved shell collapses
//   authentic  share of the visible pixels at each yaw that are source material
//              rather than borrowed from the opposite face
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {project,faceNormal,authentic,skin,mend,mirror,blank,turn,turnNormal,
        frameOf,render,enlarge,paste,text} from './sprite-skin-prototype.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const exportRoot=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
const art=JSON.parse(fs.readFileSync(path.join(root,'assets/world3d/v2/structures/towns.vox.json'),'utf8'));
const sprites=new Map(JSON.parse(fs.readFileSync(path.join(exportRoot,'sprites.json'),'utf8')).map(s=>[s.id,s]));
const out=path.join(root,'build/v2/SPRITE-SKIN-20261108');
fs.mkdirSync(out,{recursive:true});

/* ------------------------------------------------------------ mass vocabulary */
//
// Still only boxes and roofs. Whatever the fit lands on, the result is a solid
// built from named parts, which is what keeps it a building from every yaw.

function boxQuads(name,x0,y0,z0,x1,y1,z1,quads){
  if(!(x1>x0&&y1>y0&&z1>z0))return;
  quads.push({kind:`${name}-top`,corners:[[x0,y1,z0],[x1,y1,z0],[x1,y1,z1],[x0,y1,z1]]});
  quads.push({kind:`${name}-z0`,corners:[[x1,y0,z0],[x0,y0,z0],[x0,y1,z0],[x1,y1,z0]]});
  quads.push({kind:`${name}-z1`,corners:[[x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]]});
  quads.push({kind:`${name}-x0`,corners:[[x0,y0,z0],[x0,y0,z1],[x0,y1,z1],[x0,y1,z0]]});
  quads.push({kind:`${name}-x1`,corners:[[x1,y0,z1],[x1,y0,z0],[x1,y1,z0],[x1,y1,z1]]});
}

function mass(p){
  const quads=[];
  const {x0,z0,w,d,eaves,roof,ridge,ox,oz}=p;
  const x1=x0+w,z1=z0+d;
  // Walls, without the top: the roof closes it.
  quads.push({kind:'wall-z0',corners:[[x1,0,z0],[x0,0,z0],[x0,eaves,z0],[x1,eaves,z0]]});
  quads.push({kind:'wall-z1',corners:[[x0,0,z1],[x1,0,z1],[x1,eaves,z1],[x0,eaves,z1]]});
  quads.push({kind:'wall-x0',corners:[[x0,0,z0],[x0,0,z1],[x0,eaves,z1],[x0,eaves,z0]]});
  quads.push({kind:'wall-x1',corners:[[x1,0,z1],[x1,0,z0],[x1,eaves,z0],[x1,eaves,z1]]});
  const a0=x0-ox,a1=x1+ox,b0=z0-oz,b1=z1+oz;
  if(roof===0){
    // Flat: a slab with its own thin rim, which is what a parapet reads as.
    boxQuads('flat',a0,eaves,b0,a1,Math.max(eaves+1,ridge),b1,quads);
  }else if(roof===1){
    const m=(z0+z1)/2;
    quads.push({kind:'roof-z0',corners:[[a1,eaves,b0],[a0,eaves,b0],[a0,ridge,m],[a1,ridge,m]]});
    quads.push({kind:'roof-z1',corners:[[a0,eaves,b1],[a1,eaves,b1],[a1,ridge,m],[a0,ridge,m]]});
    quads.push({kind:'gable-x0',corners:[[x0,eaves,z0],[x0,eaves,z1],[x0,ridge,m]]});
    quads.push({kind:'gable-x1',corners:[[x1,eaves,z1],[x1,eaves,z0],[x1,ridge,m]]});
  }else if(roof===2){
    const m=(x0+x1)/2;
    quads.push({kind:'roof-x0',corners:[[a0,eaves,b0],[a0,eaves,b1],[m,ridge,b1],[m,ridge,b0]]});
    quads.push({kind:'roof-x1',corners:[[a1,eaves,b1],[a1,eaves,b0],[m,ridge,b0],[m,ridge,b1]]});
    quads.push({kind:'gable-z0',corners:[[x1,eaves,z0],[x0,eaves,z0],[m,ridge,z0]]});
    quads.push({kind:'gable-z1',corners:[[x0,eaves,z1],[x1,eaves,z1],[m,ridge,z1]]});
  }else{
    // Hip: four slopes onto a short ridge along the longer axis.
    const alongX=w>=d,mx=(a0+a1)/2,mz=(b0+b1)/2;
    const half=(alongX?(a1-a0):(b1-b0))*0.25;
    const r0=alongX?[mx-half,ridge,mz]:[mx,ridge,mz-half];
    const r1=alongX?[mx+half,ridge,mz]:[mx,ridge,mz+half];
    quads.push({kind:'roof-z0',corners:[[a1,eaves,b0],[a0,eaves,b0],r0,r1]});
    quads.push({kind:'roof-z1',corners:[[a0,eaves,b1],[a1,eaves,b1],r1,r0]});
    quads.push({kind:'roof-x0',corners:[[a0,eaves,b0],[a0,eaves,b1],r0]});
    quads.push({kind:'roof-x1',corners:[[a1,eaves,b1],[a1,eaves,b0],r1]});
  }
  if(p.annex)boxQuads('annex',p.ax,0,p.az,p.ax+p.aw,p.ah,p.az+p.ad,quads);
  if(p.stack)boxQuads('stack',p.sx,p.sy,p.sz,p.sx+p.sw,p.sh,p.sz+p.sd,quads);
  for(const q of quads)q.normal=faceNormal(q.corners[0],q.corners[1],q.corners[2]);
  return quads;
}

const OPPOSITE_SIDE={x0:'x1',x1:'x0',z0:'z1',z1:'z0',top:'top'};
const opposite=kind=>{
  const at=kind.lastIndexOf('-');
  return kind.slice(0,at+1)+(OPPOSITE_SIDE[kind.slice(at+1)]??kind.slice(at+1));
};

/* ------------------------------------------------------------------ measuring */

function rasterise(quads,frame,azimuth,w,d){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const q of quads){
    const p=q.corners.map(c=>project(turn(c,azimuth,w,d)));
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
const iou=(a,b)=>{
  let both=0,either=0;
  for(let i=0;i<a.length;i++){if(a[i]&&b[i])both++;if(a[i]||b[i])either++;}
  return either?both/either:0;
};

/* ------------------------------------------------------------------ the search */

/**
 * The score has to hold for every side, so it is the worst of the sides, not the
 * one that has a drawing. Yaw 0 is measured against the original. The other
 * three have no drawing anywhere in OpenGFX, so they are measured against what
 * the same solid owes itself: the half turn against yaw 0 mirrored and the two
 * quarter turns against each other. A box keeps those near one; a shape bent to
 * flatter one projection loses them, which is exactly what must not pass.
 */
const ALL_SIDES=process.env.ONE_SIDE!=='1';
function score(p,want,sprite,span){
  const quads=mass(p);
  const frame={left:-p.dx,top:-p.dy,width:sprite.width,height:sprite.height};
  const front=rasterise(quads,frame,0,0,0);
  const fit=iou(want,front);
  if(!ALL_SIDES)return {iou:fit,fit,sides:[fit],quads,frame};
  const wide={left:frame.left-24,top:frame.top-24,width:sprite.width+48,height:sprite.height+48};
  const masks=[0,1,2,3].map(a=>rasterise(quads,wide,a,span.w,span.d));
  const flip=mask=>{
    const out=new Uint8Array(mask.length);
    for(let y=0;y<wide.height;y++)for(let x=0;x<wide.width;x++)
      out[y*wide.width+x]=mask[y*wide.width+(wide.width-1-x)];
    return out;
  };
  const half=iou(masks[0],flip(masks[2])),quarter=iou(masks[1],flip(masks[3]));
  return {iou:Math.min(fit,half,quarter),fit,half,quarter,sides:[fit,half,quarter],quads,frame};
}

const INT=['dx','dy','x0','z0','w','d','eaves','ridge','ox','oz',
  'ax','az','aw','ad','ah','sx','sy','sz','sw','sd','sh'];
const LIMIT={w:[2,24],d:[2,24],eaves:[2,200],ridge:[2,220],ox:[0,4],oz:[0,4],
  x0:[-6,22],z0:[-6,22],dx:[-8,8],dy:[-8,8],
  ax:[-6,24],az:[-6,24],aw:[1,20],ad:[1,20],ah:[1,200],
  sx:[-6,24],sz:[-6,24],sw:[1,12],sd:[1,12],sy:[0,200],sh:[1,220]};

function climb(start,want,sprite,span){
  let best=start,bestScore=score(best,want,sprite,span).iou;
  for(const step of [4,2,1]){
    let moved=true;
    while(moved){
      moved=false;
      for(const key of INT){
        for(const delta of [step,-step]){
          const next={...best,[key]:best[key]+delta};
          const [lo,hi]=LIMIT[key]??[-99,999];
          if(next[key]<lo||next[key]>hi)continue;
          if(next.ridge<next.eaves)continue;
          const s=score(next,want,sprite,span).iou;
          if(s>bestScore+1e-6){best=next;bestScore=s;moved=true;}
        }
      }
      for(const key of ['roof','annex','stack']){
        const options=key==='roof'?[0,1,2,3]:[0,1];
        for(const value of options){
          if(best[key]===value)continue;
          const next={...best,[key]:value};
          const s=score(next,want,sprite,span).iou;
          if(s>bestScore+1e-6){best=next;bestScore=s;moved=true;}
        }
      }
    }
  }
  return {params:best,iou:bestScore};
}

function fit(sprite,native){
  const span={w:Math.max(native.w,24),d:Math.max(native.d,24)};
  const want=new Uint8Array(sprite.width*sprite.height);
  for(let i=0;i<want.length;i++)want[i]=sprite.rgba[i*4+3]>=250?1:0;
  const h=native.h;
  let best=null;
  for(const w of [6,10,14,16])for(const d of [6,10,14,16])
  for(const e of [0.3,0.5,0.7])for(const roof of [0,1,2,3]){
    const seed={dx:0,dy:0,x0:native.x0,z0:native.z0,w,d,
      eaves:Math.max(2,Math.round(h*e)),roof,ridge:h,ox:1,oz:1,
      annex:0,ax:native.x0,az:native.z0,aw:6,ad:6,ah:Math.round(h*0.4),
      stack:0,sx:native.x0+6,sy:Math.round(h*0.5),sz:native.z0+6,sw:3,sd:3,sh:h};
    // Centre the seed on the drawing before climbing, so the climb starts close.
    let left=Infinity,top=Infinity,right=-Infinity,bottom=-Infinity;
    for(const q of mass(seed))for(const c of q.corners){
      const [x,y]=project(c);
      left=Math.min(left,x);right=Math.max(right,x);top=Math.min(top,y);bottom=Math.max(bottom,y);
    }
    let wl=Infinity,wt=Infinity,wr=-Infinity,wb=-Infinity;
    for(let y=0;y<sprite.height;y++)for(let x=0;x<sprite.width;x++)if(want[y*sprite.width+x]){
      wl=Math.min(wl,x);wr=Math.max(wr,x);wt=Math.min(wt,y);wb=Math.max(wb,y);
    }
    seed.dx=Math.round(wl-left+((wr-wl)-(right-left))/2);
    seed.dy=Math.round(wb-bottom);
    const got=climb(seed,want,sprite,span);
    if(!best||got.iou>best.iou)best=got;
    if(best.iou>=0.995)break;
  }
  const final=score(best.params,want,sprite,span);
  return {...best,...final,want};
}

/* ----------------------------------------------------------------------- main */

const ROOTS=[25,24,37,13,60];
const SCALE=4,TARGET=0.975,report=[],rows=[];

for(const id of ROOTS){
  const house=art.houses.find(h=>h.id===id);
  const [dx,dz,sx,sz,h]=house.draws[3];
  const meta=sprites.get(house.draws[3][6]);
  const image=decodePNG(fs.readFileSync(path.join(exportRoot,meta.file)));
  const sprite={...image,id:house.draws[3][6]};
  const native={x0:dx,z0:dz,w:sx,d:sz,h};

  const best=fit(sprite,native);
  const quads=best.quads,p=best.params;
  const span={w:Math.max(native.w,p.x0+p.w,p.annex?p.ax+p.aw:0),
              d:Math.max(native.d,p.z0+p.d,p.annex?p.az+p.ad:0)};

  const skins=new Map();
  for(const q of quads){
    q.seen=authentic(q.normal);
    if(q.seen)skins.set(q.kind,mend(skin(q,sprite,best.frame)));
  }
  let borrowed=0;
  for(const q of quads){
    if(q.seen){q.texture=skins.get(q.kind);continue;}
    const from=skins.get(opposite(q.kind));
    q.texture=from?mirror(from):{width:1,height:1,rgba:Buffer.from([140,140,140,255])};
    borrowed++;
  }

  // What each yaw is actually worth.
  const frame=frameOf(quads,span.w,span.d);
  const silhouettes=[0,1,2,3].map(a=>rasterise(quads,frame,a,span.w,span.d));
  const flip=mask=>{
    const out=new Uint8Array(mask.length);
    for(let y=0;y<frame.height;y++)for(let x=0;x<frame.width;x++)
      out[y*frame.width+x]=mask[y*frame.width+(frame.width-1-x)];
    return out;
  };
  const halfTurn=Number(iou(silhouettes[0],flip(silhouettes[2])).toFixed(4));
  const quarterTurn=Number(iou(silhouettes[1],flip(silhouettes[3])).toFixed(4));
  const shareSeen=[0,1,2,3].map(a=>{
    let seen=0,all=0;
    for(const q of quads){
      const n=turnNormal(q.normal,a);
      if(n[0]+n[1]+n[2]<=1e-6)continue;
      const area=rasterise([q],frame,a,span.w,span.d).reduce((n2,v)=>n2+v,0);
      all+=area;if(q.seen)seen+=area;
    }
    return Number((all?seen/all:0).toFixed(3));
  });

  const views=[0,1,2,3].map(a=>enlarge(render(quads,frame,{azimuth:a,w:span.w,d:span.d}),SCALE));
  const marks=[0,1,2,3].map(a=>enlarge(render(quads,frame,{azimuth:a,w:span.w,d:span.d,mark:true}),SCALE));
  const flat=blank(sprite.width,sprite.height);
  for(let i=0;i<sprite.width*sprite.height;i++)
    if(sprite.rgba[i*4+3]>=250){flat.rgba.set(sprite.rgba.subarray(i*4,i*4+3),i*4);flat.rgba[i*4+3]=255;}
  const cells=[enlarge(flat,SCALE),...views,...marks];
  const gap=10,label=16,height=Math.max(...cells.map(c=>c.height));
  const row=blank(cells.reduce((n,c)=>n+c.width+gap,0)-gap,height+label);
  let at=0;
  for(const cell of cells){paste(row,cell,at,label+height-cell.height);at+=cell.width+gap;}
  text(row,`ROOT ${id} WORST ${best.iou.toFixed(4)} ${best.iou>=TARGET?'PASS':'UNDER'} FIT ${best.fit.toFixed(4)} HALFTURN ${halfTurn} QUARTER ${quarterTurn} SEEN ${shareSeen.join('/')} TRI ${quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0)}`,0,4,2);
  rows.push(row);
  fs.writeFileSync(path.join(out,`${String(id).padStart(3,'0')}-refit-allsides.png`),encodePNG(row));

  report.push({root:id,sprite:sprite.id,worst_side:Number(best.iou.toFixed(4)),
    fit_front:Number(best.fit.toFixed(4)),target:TARGET,
    reaches_target:best.iou>=TARGET,half_turn:halfTurn,quarter_turn:quarterTurn,
    authentic_share_by_yaw:shareSeen,params:p,native,
    triangles:quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0),
    faces:quads.length,faces_borrowed:borrowed});
}

const gap=12;
const sheet=blank(Math.max(...rows.map(r=>r.width))+16,rows.reduce((n,r)=>n+r.height+gap,0)+30);
text(sheet,'REFIT TO 0.975 ON EVERY SIDE - ORIGINAL - FOUR YAWS - SAME FOUR WITH BORROWED SIDES IN MAGENTA',8,6,2);
let at=22;
for(const row of rows){paste(sheet,row,8,at);at+=row.height+gap;}
fs.writeFileSync(path.join(out,'refit-allsides-sheet.png'),encodePNG(sheet));
fs.writeFileSync(path.join(out,'refit-allsides-report.json'),JSON.stringify({target:TARGET,rows:report},null,2)+'\n');
console.table(report.map(r=>({root:r.root,worst:r.worst_side,front:r.fit_front,pass:r.reaches_target,half:r.half_turn,
  quarter:r.quarter_turn,seen:r.authentic_share_by_yaw.join('/'),tri:r.triangles})));
