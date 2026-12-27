// GPL-2.0-only. Let the metric find the footprint instead of trusting one formula.
//
// `draft-recipes.mjs` derives footprint, placement and height by inverting the
// projection for a square block. That is right for a building squared up with the
// tile and wrong for anything else, which showed as two opposite faults: a stadium
// piece far too big, a fence far too small. Here the same five numbers are searched
// against the sprite's own silhouette by coordinate descent, starting from the
// derived estimate so a good guess is never thrown away.
//
// Only the silhouette is rasterised: no atlas, no UV, no colour. That keeps a full
// catalogue sweep cheap enough to run from the command line.
import {readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';
import {buildRecipe,TILE_SIZE} from './voxel-primitives.mjs';
import {draftRecipes} from './draft-recipes.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));
const TARGET=0.95,MAX_MASSES=6,MIN_GAIN=0.004; // Stop adding boxes once they stop paying.

/** Coverage mask of a world-unit mesh under OpenTTD's projection. */
function silhouette(mesh,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  const screen=mesh.positions.map(([wx,wy,wz])=>[(wy-wx)*2-frame.left,(wy+wx)-wz-frame.top]);
  for(let i=0;i<mesh.indices.length;i+=3){
    const p=[mesh.indices[i],mesh.indices[i+1],mesh.indices[i+2]].map(j=>screen[j]);
    const area=(p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(p[1][1]-p[0][1]);
    if(Math.abs(area)<1e-9)continue;
    const x0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[0])))),x1=Math.min(frame.width-1,Math.ceil(Math.max(...p.map(v=>v[0]))));
    const y0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[1])))),y1=Math.min(frame.height-1,Math.ceil(Math.max(...p.map(v=>v[1]))));
    for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++){
      const px=x+.5,py=y+.5;
      const w0=((p[1][0]-px)*(p[2][1]-py)-(p[2][0]-px)*(p[1][1]-py))/area;
      const w1=((p[2][0]-px)*(p[0][1]-py)-(p[0][0]-px)*(p[2][1]-py))/area;
      if(w0<0||w1<0||1-w0-w1<0)continue;
      mask[y*frame.width+x]=1;
    }
  }
  return mask;
}

/** Topmost covered row per screen column: the roofline, in one array. */
function skyline(mask,frame){
  const top=new Int32Array(frame.width).fill(-1);
  for(let x=0;x<frame.width;x++)
    for(let y=0;y<frame.height;y++)if(mask[y*frame.width+x]){top[x]=y;break;}
  return top;
}

/**
 * Mean vertical error of the roofline, in pixels. A box that fills the tile
 * already matches the silhouette almost perfectly, so IoU gives the search no
 * reason to model a roof at all. The skyline does: a terrace, a raised wing or
 * a spire all show up here and nowhere else.
 */
function skylineError(a,b){
  let n=0,sum=0;
  for(let x=0;x<a.length;x++){
    if(a[x]<0&&b[x]<0)continue;
    n++;sum+=a[x]<0||b[x]<0?8:Math.abs(a[x]-b[x]);
  }
  return n?sum/n:0;
}

const iou=(a,b)=>{let both=0,union=0;for(let i=0;i<a.length;i++){const x=a[i],y=b[i];if(x||y)union++;if(x&&y)both++;}return union?both/union:0;};

/** The ground tile belongs to the comparison, exactly as the metric sees it. */
const groundQuad=()=>({positions:[[0,0,0],[TILE_SIZE,0,0],[TILE_SIZE,TILE_SIZE,0],[0,TILE_SIZE,0]],indices:[0,1,2,0,2,3]});

/** Both meshes in one mask, so the search optimises what will be measured. */
function candidate(parts,frame){
  // A height field can empty itself out; the bare tile is still a valid candidate.
  const ground=groundQuad();
  const a=parts.length?silhouette(buildRecipe(parts),frame):new Uint8Array(frame.width*frame.height);
  const b=silhouette(ground,frame);
  for(let i=0;i<a.length;i++)if(b[i])a[i]=1;
  return a;
}

/**
 * A base block with a searched cap, plus any number of further boxes. Ordinary
 * buildings need one mass; a grandstand, a works with a chimney or a tree with a
 * crown need several, so the search keeps adding until it stops paying.
 */
function shape({f,fy,x0,y0,height,eaves,roof=0,extra=[]}){
  const sx=Number(f.toFixed(2)),sy=Number((fy??f).toFixed(2)),ox=Number(x0.toFixed(2)),oy=Number(y0.toFixed(2));
  const parts=[];
  if(height<1)parts.push(["box",ox,oy,0,sx,sy,1]);
  else{
    const wall=Math.max(0.5,Math.min(height,eaves)),cap=height-wall;
    parts.push(["box",ox,oy,0,sx,sy,Number(wall.toFixed(2))]);
    if(cap>0.5){
      const rx=Number((ox-0.6).toFixed(2)),ry=Number((oy-0.6).toFixed(2));
      const w=Number((sx+1.2).toFixed(2)),d=Number((sy+1.2).toFixed(2)),h=Number(cap.toFixed(2));
      if(roof===0)parts.push(["hip",rx,ry,Number(wall.toFixed(2)),w,d,h,Math.min(sx,sy)/2>2.5?2:Math.max(0.5,Math.min(sx,sy)/4)]);
      else if(roof===1)parts.push(["gable",rx,ry,Number(wall.toFixed(2)),w,d,h]);
      else parts.push(["wedge",rx,ry,Number(wall.toFixed(2)),w,d,h,(roof-2)%4]);
    }
  }
  for(const m of extra)if(m.h>0.4&&m.fx>0.4&&m.fy>0.4)
    parts.push(["box",Number(m.x.toFixed(2)),Number(m.y.toFixed(2)),Number(m.z.toFixed(2)),
      Number(m.fx.toFixed(2)),Number(m.fy.toFixed(2)),Number(m.h.toFixed(2))]);
  return parts;
}

/**
 * When a few primitives cannot reach the target, fall back to a height field:
 * one column per grid cell, each column's height searched against the silhouette.
 * It is still only `box`, but it stops being a readable recipe, so it is used
 * only where the block fit falls short.
 */
function columnShape(heights,cells,cell){
  const parts=[];
  for(let i=0;i<cells;i++)for(let j=0;j<cells;j++){
    const h=heights[i*cells+j];
    if(h>0.4)parts.push(["box",Number((i*cell).toFixed(2)),Number((j*cell).toFixed(2)),0,
      Number(cell.toFixed(2)),Number(cell.toFixed(2)),Number(h.toFixed(2))]);
  }
  return parts;
}

/**
 * Half-turn twin of one part about the tile centre. Buildings and industry are
 * authored axially symmetric, so the search looks for the best symmetric object
 * rather than symmetrising a lopsided one afterwards. Without this the fit wins
 * on the sprite's own angle and loses badly on the other three.
 */
function mirrorPart(part){
  const [name,...a]=part,r=v=>Number(v.toFixed(2));
  if(name==='box')return ['box',r(16-a[0]-a[3]),r(16-a[1]-a[4]),a[2],a[3],a[4],a[5]];
  if(name==='hip')return ['hip',r(16-a[0]-a[3]),r(16-a[1]-a[4]),a[2],a[3],a[4],a[5],a[6]];
  if(name==='gable')return ['gable',r(16-a[0]-a[3]),r(16-a[1]-a[4]),a[2],a[3],a[4],a[5]];
  if(name==='wedge')return ['wedge',r(16-a[0]-a[3]),r(16-a[1]-a[4]),a[2],a[3],a[4],a[5],(a[6]+2)%4];
  return null; // trunk and foliage are already centred on their own axis.
}

/** Add each part's twin unless the part is its own twin. */
function symmetrise(parts){
  const out=[];
  for(const part of parts){
    out.push(part);
    const twin=mirrorPart(part);
    if(!twin)continue;
    // A mass near the tile centre is its own twin: its mirror lands almost on
    // top of it, which only doubles the geometry and invites z-fighting.
    // Overlap decides, not distance, so small masses stay distinct.
    const span=(a,b,c,d)=>Math.max(0,Math.min(a+c,b+d)-Math.max(a,b));
    const over=span(part[1],twin[1],part[4],twin[4])*span(part[2],twin[2],part[5],twin[5]);
    const area=part[4]*part[5];
    if(!(area>0&&over/area>0.8))out.push(twin);
  }
  return out;
}

/** A tree is a trunk with a crown; the block vocabulary has no word for it. */
function treeShape({r,th,cx,cy,crx,cry,cz,ch,fullness}){
  const parts=[["trunk",Number((cx-r).toFixed(2)),Number((cy-r).toFixed(2)),0,
    Number(r.toFixed(2)),Number(th.toFixed(2)),6]];
  if(ch>1&&crx>0.5)parts.push(["foliage",Number((cx-crx).toFixed(2)),Number((cy-cry).toFixed(2)),
    Number(cz.toFixed(2)),Number(crx.toFixed(2)),Number(cry.toFixed(2)),Number(ch.toFixed(2)),4,
    Number(fullness.toFixed(2))]);
  return parts;
}

/** One sprite's own frame, in screen pixels, large enough for every candidate. */
const spriteFrame=(record,image)=>({left:Math.min(record.offset[0],-32)-4,top:Math.min(record.offset[1],0)-4,
  width:Math.max(record.offset[0]+image.width,32)-Math.min(record.offset[0],-32)+8,
  height:Math.max(record.offset[1]+image.height,32)-Math.min(record.offset[1],0)+8});

/** Target mask: the building sprite over its ground tile, both at native offsets. */
function targetMask(images,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const {image,offset} of images)
    for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
      if(image.rgba[(y*image.width+x)*4+3]===0)continue;
      const fx=offset[0]+x-frame.left,fy=offset[1]+y-frame.top;
      if(fx<0||fy<0||fx>=frame.width||fy>=frame.height)continue;
      mask[fy*frame.width+fx]=1;
    }
  return mask;
}

export async function fitRecipes(exportDir,limit,subject='towns'){
  exportDir=path.resolve(exportDir);
  const {models}=await draftRecipes(exportDir,limit,subject);
  const records=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const byId=new Map(records.filter(s=>s.climate===0).map(s=>[s.id,s]));
  const cache=new Map();
  const load=async id=>{
    if(cache.has(id))return cache.get(id);
    const record=byId.get(id);
    const entry={record,image:decodePNG(await readFile(path.join(exportDir,record.file)))};
    cache.set(id,entry);return entry;
  };
  // Hand-authored shapes win over the search: these are the ones a fitted block
  // can never be, and a search would only grind against its own vocabulary.
  let manual={models:{}};
  try{manual=JSON.parse(await readFile(path.join(root,'web/object-catalog/recipes/houses-manual.json'),'utf8'));}
  catch(error){if(error.code!=='ENOENT')throw error;}
  const report=[];
  for(const [id,model] of Object.entries(models)){
    const authored=manual.models[id];
    const state=model.states[0],m=model.measured;
    const {record,image}=await load(state.source_sprite);
    const ground=await load(state.ground_sprite);
    const frame=spriteFrame(record,image);
    const target=targetMask([{image:ground.image,offset:ground.record.offset},{image,offset:record.offset}],frame);
    const targetSky=skyline(target,frame);
    // Two things the plain silhouette misses. Symmetry: the output is symmetric,
    // so the search must score the symmetric object, not a lopsided one that is
    // mirrored afterwards. Roofline: a box filling the tile already matches the
    // outline, so without this term nothing pushes the fit towards a roof.
    const SKYLINE_WEIGHT=0.02;
    const rate=mask=>iou(target,mask)-SKYLINE_WEIGHT*skylineError(targetSky,skyline(mask,frame));
    const score=p=>rate(candidate(symmetrise(shape(p)),frame));
    // Measured, not assumed: on the same sprites the block search scores 0.887 and
    // this trunk-and-crown shape only 0.825, because a smooth crown cannot follow
    // ragged pixel foliage while a height field can. The shape stays available
    // behind a switch; the default is whatever measures better.
    if(subject==='trees'&&process.env.WORLD3D_TREE_SHAPE){
      // Height comes from the sprite the same way as for a building; the rest is
      // searched, including how far the crown sits between a cone and a dome.
      const tall=Math.max(4,m.world_height);
      let tree={r:1.6,th:tall*0.45,cx:8,cy:8,crx:Math.max(2,m.footprint/2),cry:Math.max(2,m.footprint/2),
        cz:tall*0.3,ch:tall*0.7,fullness:1};
      const treeScore=p=>rate(candidate(symmetrise(treeShape(p)),frame));
      let score2=treeScore(tree);
      const limits={r:[0.6,5],th:[2,120],cx:[2,14],cy:[2,14],crx:[1,10],cry:[1,10],cz:[0,110],ch:[1,110],fullness:[0.15,1.6]};
      for(let pass=0;pass<4;pass++)
        for(const [axis,[lo,hi]] of Object.entries(limits)){
          const reach=axis==='fullness'?0.6:4,step=axis==='fullness'?0.1:0.5;
          for(let delta=-reach;delta<=reach;delta+=step){
            if(!delta)continue;
            const value=Number((tree[axis]+delta).toFixed(2));
            if(value<lo||value>hi)continue;
            const trial={...tree,[axis]:value};
            const got=treeScore(trial);
            if(got>score2+1e-6){score2=got;tree=trial;}
          }
        }
      const parts=treeShape(tree);
      model.name=`${model.name.replace(/ · .*$/,'')} · kmen a koruna`;
      model.measured={...m,tree,silhouette_iou:Number(score2.toFixed(4)),masses:parts.length,
        fitted:{f:Number((tree.crx*2).toFixed(2)),fy:Number((tree.cry*2).toFixed(2)),
          x0:Number((tree.cx-tree.crx).toFixed(2)),y0:Number((tree.cy-tree.cry).toFixed(2)),
          height:Number((tree.cz+tree.ch).toFixed(2)),roof_shape:'foliage',
          single_mass_iou:Number(score2.toFixed(4)),silhouette_iou:Number(score2.toFixed(4))},
        derived_iou:Number(score2.toFixed(4))};
      for(const st of model.states)st.parts=parts;
      report.push({id,from:0,to:Number(score2.toFixed(4)),masses:parts.length,hit:score2>=TARGET});
      continue;
    }
    const inBounds=p=>p.f>=0.8&&p.f<=18&&p.fy>=0.8&&p.fy<=18&&p.height>=0&&p.height<=120
      &&p.eaves>=0.5&&p.x0>=-2&&p.y0>=-2&&p.x0<=17&&p.y0<=17;
    let best={f:m.footprint,fy:m.footprint,x0:m.origin[0],y0:m.origin[1],
      height:Math.max(0,m.world_height),eaves:Math.max(0.5,m.world_height*0.7),roof:0,extra:[]};
    let bestScore=score(best);
    const start=bestScore;
    for(const roof of [0,1,2,3,4,5]){
      const value=score({...best,roof});
      if(value>bestScore+1e-6){bestScore=value;best={...best,roof};}
    }
    /** Coordinate descent over the base block, one number at a time. */
    const refineBase=step=>{
      for(let pass=0;pass<3;pass++)for(const [axis,reach] of [['f',4],['fy',4],['x0',3],['y0',3],['height',4],['eaves',4]]){
        for(let delta=-reach;delta<=reach;delta+=step){
          if(!delta)continue;
          const trial={...best,[axis]:Number((best[axis]+delta).toFixed(2))};
          if(!inBounds(trial))continue;
          const value=score(trial);
          if(value>bestScore+1e-6){bestScore=value;best=trial;}
        }
      }
    };
    refineBase(0.5);
    /** Add one more box: sweep the tile for a seed, then descend on it. */
    const addMass=()=>{
      let seed=null,seedScore=bestScore,seedBase=best;
      const tall=Math.max(1,best.height);
      // The base block is fitted to the full envelope, so a roof wing has nowhere
      // to stand: adding it alone always loses. The seed therefore tries lowering
      // the base at the same time, which is the one move that crosses that valley.
      for(const drop of [0,tall*0.08,tall*0.16,tall*0.28])
        for(const x of [0,4,8,12])for(const y of [0,4,8,12])
          for(const [fx,fy2] of [[4,4],[2,14],[14,2],[8,8],[6,6]])
            for(const z of [0,tall/2,tall-drop]){
              if(tall-drop<1)continue;
              const base={...best,height:Number((tall-drop).toFixed(2)),
                eaves:Math.min(best.eaves,Math.max(0.5,tall-drop-0.5))};
              const mass={x,y,z:Number(z.toFixed(2)),fx,fy:fy2,h:Math.max(1,tall/2)};
              const value=score({...base,extra:[...base.extra,mass]});
              if(value>seedScore+1e-6){seedScore=value;seed=mass;seedBase=base;}
            }
      if(!seed)return 0;
      let holder={...seedBase,extra:[...seedBase.extra,seed]},holderScore=seedScore;
      const last=holder.extra.length-1;
      for(let pass=0;pass<3;pass++)for(const [axis,reach] of [['fx',4],['fy',4],['x',4],['y',4],['z',4],['h',4]]){
        for(let delta=-reach;delta<=reach;delta+=0.5){
          if(!delta)continue;
          const extra=holder.extra.slice();
          const mass={...extra[last],[axis]:Number((extra[last][axis]+delta).toFixed(2))};
          if(mass.fx<0.4||mass.fy<0.4||mass.fx>18||mass.fy>18)continue;
          if(mass.h<0.4||mass.h>120||mass.z<0||mass.z>120)continue;
          if(mass.x<-2||mass.y<-2||mass.x>17||mass.y>17)continue;
          extra[last]=mass;
          const value=score({...holder,extra});
          if(value>holderScore+1e-6){holderScore=value;holder={...holder,extra};}
        }
      }
      const gain=holderScore-bestScore;
      if(gain>MIN_GAIN){best=holder;bestScore=holderScore;}
      return gain;
    };
    const single=bestScore;
    while(best.extra.length<MAX_MASSES)if(addMass()<=MIN_GAIN)break;
    // A last quarter-unit pass on the base, now that the masses are placed.
    refineBase(0.25);
    // Height field as a second opinion, only where the block fit missed the target.
    let columns=null,columnScore=0;
    if(bestScore<TARGET){
      const cells=Number(process.env.WORLD3D_COLUMNS||8),cell=16/cells,top=Math.max(2,best.height);
      const heights=new Array(cells*cells).fill(0);
      for(let i=0;i<cells;i++)for(let j=0;j<cells;j++){
        const cx=i*cell+cell/2,cy=j*cell+cell/2;
        heights[i*cells+j]=cx>=best.x0&&cx<=best.x0+best.f&&cy>=best.y0&&cy<=best.y0+best.fy?top:0;
      }
      const columnFor=h=>rate(candidate(symmetrise(columnShape(h,cells,cell)),frame));
      columnScore=columnFor(heights);
      const ladder=[0,1,2,3,5,8,12,18,26,36,50,70,95,120].filter(v=>v<=top*1.6);
      for(let pass=0;pass<2;pass++)for(let k=0;k<heights.length;k++){
        const was=heights[k];let bestH=was,bestV=columnScore;
        for(const h of ladder){
          if(h===was)continue;
          heights[k]=h;
          const value=columnFor(heights);
          if(value>bestV+1e-6){bestV=value;bestH=h;}
        }
        heights[k]=bestH;columnScore=bestV;
      }
      columns=symmetrise(columnShape(heights,cells,cell));
    }
    let parts=symmetrise(shape(best)),authoredWins=false,usedColumns=false;
    if(columns&&columnScore>bestScore+0.01){parts=columns;bestScore=columnScore;usedColumns=true;}
    if(authored){
      // A hand-authored shape always wins. It carries interior structure — a
      // terrace, a wing, a chimney — that neither the silhouette nor the roofline
      // can see, so letting it lose on those numbers would throw the structure
      // away in favour of a box that measures the same. Symmetry still applies.
      parts=symmetrise(authored.parts);
      bestScore=rate(candidate(parts,frame));
      authoredWins=true;
    }
    model.name=authoredWins?`${authored.name} · ručně`:usedColumns?`${model.name.replace(/ · .*$/,'')} · sloupce`:`${model.name.replace(/ · .*$/,'')} · ${1+best.extra.length} hmot`;
    model.measured={...m,authored:authoredWins,masses:authoredWins||usedColumns?parts.length:1+best.extra.length,columns:usedColumns,
      fitted:{...best,footprint:[best.f,best.fy],roof_shape:['hip','gable','wedge0','wedge1','wedge2','wedge3'][best.roof??0],single_mass_iou:Number(single.toFixed(4)),silhouette_iou:Number(bestScore.toFixed(4))},
      derived_iou:Number(start.toFixed(4))};
    for(const s of model.states)s.parts=parts;
    report.push({id,from:Number(start.toFixed(4)),to:Number(bestScore.toFixed(4)),masses:parts.length,authored:authoredWins,columns:usedColumns,hit:bestScore>=TARGET});
  }
  return {models,report};
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length<4){console.error('Usage: node web/object-catalog/fit-recipes.mjs <native-export> <out.json> [limit] [towns|industries|trees]');process.exitCode=1;}
  else{
    const {models,report}=await fitRecipes(process.argv[2],Number(process.argv[4]||0),process.argv[5]||'towns');
    const out={format:1,license:'GPL-2.0-only',
      reference:'OpenGFX 8.0 ogfx1_base.grf; one fitted draft per unique finished town sprite',
      authoring:'Footprint, placement, height and eaves searched against the sprite silhouette by coordinate descent from the derived estimate. Shape vocabulary only; no geometry is traced from the artwork.',
      review_status:'draft',models};
    await writeFile(path.resolve(process.argv[3]),JSON.stringify(out,null,2)
      .replace(/\[\s*\n\s*"(box|hip|gable|prism|wedge|round|cone|dome)",\s*\n\s*((?:-?[\d.]+,\s*\n\s*)*-?[\d.]+)\s*\n\s*\]/g,
        (_,name,args)=>`["${name}", ${args.replace(/\s*\n\s*/g,' ')}]`)+'\n');
    const searched=report;
    const gain=searched.map(r=>r.to-r.from).sort((a,b)=>a-b);
    const mean=a=>a.reduce((n,v)=>n+v,0)/a.length;
    console.log(`PASS: ${report.length} spritů prohledáno, ruční recept zvítězil u ${report.filter(r=>r.authored).length}.`);
    console.log(`  silueta: z ${mean(searched.map(r=>r.from)).toFixed(3)} na ${mean(searched.map(r=>r.to)).toFixed(3)}`
      +`, zlepšeno ${gain.filter(g=>g>0.001).length}, beze změny ${gain.filter(g=>Math.abs(g)<=0.001).length}`);
    console.log(`  cíl ${TARGET} splnilo ${report.filter(r=>r.hit).length} z ${report.length}; sloupcový tvar u ${report.filter(r=>r.columns).length}; průměrně ${(report.reduce((n,r)=>n+r.masses,0)/report.length).toFixed(1)} dílů na model`);
    for(const r of searched.slice().sort((a,b)=>(b.to-b.from)-(a.to-a.from)).slice(0,5))
      console.log(`   ${r.id.padEnd(14)} ${r.from.toFixed(3)} -> ${r.to.toFixed(3)}`);
  }
}
