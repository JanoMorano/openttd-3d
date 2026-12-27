// GPL-2.0-only. Read a facade's window grid off the sprite, then build it.
//
// The shape search was blind to structure because a box already matches the
// silhouette. The windows are not in the silhouette — they are in the pixels —
// and they are strictly periodic, which makes them easy to count. From the
// number of storeys and window axes the whole facade follows: corner piers,
// pilasters between the axes and a band at each floor line. The windows
// themselves are never modelled; they sit in the shadow those parts cast, which
// is exactly how the original artwork reads.
import {readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';
import {draftRecipes} from './draft-recipes.mjs';
import {buildRecipe} from './voxel-primitives.mjs';
import {silhouetteOf} from './iso-render.mjs';
const root=fileURLToPath(new URL('../../',import.meta.url));
const TILE=16;

/** Glass in OpenGFX reads blue against brick and stone alike. */
const glassy=(r,g,b)=>b>r+12&&b>g+8;

/** Sample the left-hand facade on a grid and mark which cells read as glass. */
function facadeGrid(image,offset,foot,top,plinth,across,up){
  const grid=[];
  for(let j=0;j<up;j++){
    const row=[];
    const wz=plinth+(top-plinth)*(j+0.5)/up;
    for(let i=0;i<across;i++){
      const wy=foot*(i+0.5)/across;
      const px=Math.round((wy-foot)*2-offset[0]),py=Math.round((wy+foot)-wz-offset[1]);
      if(px<0||py<0||px>=image.width||py>=image.height){row.push(0);continue;}
      const o=(py*image.width+px)*4;
      row.push(image.rgba[o+3]===255&&glassy(image.rgba[o],image.rgba[o+1],image.rgba[o+2])?1:0);
    }
    grid.push(row);
  }
  return grid;
}

/**
 * Count by spacing, not by how many runs are visible. The bottom of a facade
 * often falls below what the artist drew, so the lowest storeys are missing from
 * the profile; their rhythm is not. Taking the median gap between window bands
 * and dividing the height by it recovers the storeys that were cut off.
 */
function countByPitch(profile,threshold,span){
  const centres=[];
  let start=-1;
  for(let i=0;i<=profile.length;i++){
    const on=i<profile.length&&profile[i]>=threshold;
    if(on&&start<0)start=i;
    else if(!on&&start>=0){centres.push((start+i-1)/2);start=-1;}
  }
  if(centres.length<2)return centres.length;
  const gaps=centres.slice(1).map((c,i)=>c-centres[i]).sort((a,b)=>a-b);
  const pitch=gaps[Math.floor(gaps.length/2)];
  if(!(pitch>0))return centres.length;
  return Math.max(centres.length,Math.round(span/(pitch/profile.length*span)));
}

/**
 * Storeys and window axes, counted from the glass itself.
 * @returns null when the facade shows no usable grid, so the caller can fall back.
 */
export function readGrid(image,offset,foot,top,plinth){
  const across=48,up=48;
  const grid=facadeGrid(image,offset,foot,top,plinth,across,up);
  const rows=grid.map(r=>r.reduce((n,v)=>n+v,0));
  const cols=Array.from({length:across},(_,i)=>grid.reduce((n,r)=>n+r[i],0));
  const floors=countByPitch(rows,Math.max(2,Math.max(...rows)*0.35),up);
  const bays=countByPitch(cols,Math.max(2,Math.max(...cols)*0.35),across);
  if(floors<2||bays<2||floors>12||bays>9)return null;
  return {floors,bays};
}

/** Everything the sprite draws, over its ground tile, in screen space. */
function spriteMask(image,offset,ground,frame){
  const mask=new Uint8Array(frame.width*frame.height);
  for(const layer of [ground,{image,offset}])
    for(let y=0;y<layer.image.height;y++)for(let x=0;x<layer.image.width;x++){
      if(layer.image.rgba[(y*layer.image.width+x)*4+3]===0)continue;
      const fx=layer.offset[0]+x-frame.left,fy=layer.offset[1]+y-frame.top;
      if(fx>=0&&fy>=0&&fx<frame.width&&fy<frame.height)mask[fy*frame.width+fx]=1;
    }
  return mask;
}

/**
 * The roof is whatever the sprite draws above the cornice, and unlike a wall it
 * really is a height field: one height per tile cell. Carve it the same way as
 * the body — tallest column that stays inside the drawing — and carry the rear
 * bound forward, or the roof ramps towards the camera instead of lying flat.
 */
function carveRoof(mask,frame,top,ceiling,cells){
  const cell=TILE/cells;
  const bound=new Array(cells*cells).fill(top);
  for(let u=0;u<cells;u++)for(let v=0;v<cells;v++){
    let best=top;
    for(let h=top+1;h<=ceiling;h++){
      const column=silhouetteOf(buildRecipe([["box",u*cell,v*cell,0,cell,cell,h]]),frame);
      let n=0,inside=0;
      for(let i=0;i<column.length;i++)if(column[i]){n++;if(mask[i])inside++;}
      if(!n||inside/n<0.97)break;
      best=h;
    }
    bound[u*cells+v]=best;
  }
  const heights=new Array(cells*cells).fill(top);
  for(let u=0;u<cells;u++)for(let v=0;v<cells;v++){
    let h=bound[u*cells+v];
    if(u)h=Math.min(h,heights[(u-1)*cells+v]);
    if(v)h=Math.min(h,heights[u*cells+v-1]);
    heights[u*cells+v]=h;
  }
  // A carved roof is a staircase. Where that staircase is really a slope — a
  // ridge or a pyramid — say so with one primitive instead of five steps, so the
  // roof reads as a roof and not as a terrace with kerbs.
  const slope=fitSlope(bound,cells,cell,top);
  if(slope)return [slope];

  // Merge equal heights above the cornice into as few boxes as possible.
  const taken=new Uint8Array(cells*cells),parts=[];
  for(let u=0;u<cells;u++)for(let v=0;v<cells;v++){
    const h=heights[u*cells+v];
    if(h<=top+0.5||taken[u*cells+v])continue;
    let width=1;
    while(u+width<cells&&heights[(u+width)*cells+v]===h&&!taken[(u+width)*cells+v])width++;
    let depth=1;
    grow: while(v+depth<cells){
      for(let k=0;k<width;k++)if(heights[(u+k)*cells+v+depth]!==h||taken[(u+k)*cells+v+depth])break grow;
      depth++;
    }
    for(let a=0;a<width;a++)for(let b=0;b<depth;b++)taken[(u+a)*cells+v+b]=1;
    parts.push(["box",Number((u*cell).toFixed(2)),Number((v*cell).toFixed(2)),Number(top.toFixed(2)),
      Number((width*cell).toFixed(2)),Number((depth*cell).toFixed(2)),Number((h-top).toFixed(2))]);
  }
  return parts;
}

/**
 * Does this height field describe a slope? Compare it with what a ridge or a
 * pyramid over the same footprint would look like and accept the better fit when
 * it is close enough. Returns a `gable`/`hip` part, or null to keep the steps.
 */
function fitSlope(bound,cells,cell,top){
  // Pro plochou střechu ve výšce H platí bound(u,v) = H + (u+v)·cell, protože
  // sloupec blíž ke kameře je nakreslený níž a smí být o tolik vyšší. Zbytek
  // po odečtení té rampy je teprve tvar střechy.
  const at=(u,v)=>bound[u*cells+v]-(u+v)*cell;
  let u0=cells,u1=-1,v0=cells,v1=-1,peak=-Infinity,floor=Infinity;
  for(let u=0;u<cells;u++)for(let v=0;v<cells;v++){
    if(bound[u*cells+v]<=top+0.5)continue;
    floor=Math.min(floor,at(u,v));
    u0=Math.min(u0,u);u1=Math.max(u1,u);v0=Math.min(v0,v);v1=Math.max(v1,v);
    peak=Math.max(peak,at(u,v));
  }
  if(u1<u0)return null;
  const rise=peak-floor;
  if(rise<2.5)return null;
  const cu=(u0+u1)/2,cv=(v0+v1)/2,su=(u1-u0)/2+0.5,sv=(v1-v0)/2+0.5;
  const ridgeU=(u,v)=>floor+rise*Math.max(0,1-Math.abs(v-cv)/sv);  // hřeben podél u
  const ridgeV=(u,v)=>floor+rise*Math.max(0,1-Math.abs(u-cu)/su);
  const pyramid=(u,v)=>floor+rise*Math.max(0,Math.min(1-Math.abs(u-cu)/su,1-Math.abs(v-cv)/sv));
  const error=f=>{let n=0,sum=0;
    for(let u=u0;u<=u1;u++)for(let v=v0;v<=v1;v++){n++;sum+=Math.abs(at(u,v)-f(u,v));}
    return n?sum/n/rise:1;};
  // Jedna strana sedlové střechy je ze spritu vidět, druhá ne, takže zbytek
  // nevychází jako hřeben, ale jako **jednostranný spád**. Primitivum na to je
  // `wedge`; pravidlo souměrnosti z něj pak udělá hřeben samo.
  const shed=dir=>(u,v)=>{
    const t=dir===0?(u1-u)/(u1-u0+1):dir===1?(v1-v)/(v1-v0+1)
      :dir===2?(u-u0)/(u1-u0+1):(v-v0)/(v1-v0+1);
    return floor+rise*Math.max(0,Math.min(1,t));
  };
  const options=[{kind:'gable',axis:'u',err:error(ridgeU)},{kind:'gable',axis:'v',err:error(ridgeV)},
    {kind:'hip',err:error(pyramid)},
    ...[0,1,2,3].map(dir=>({kind:'wedge',dir,err:error(shed(dir))}))];
  const best=options.reduce((a,b)=>b.err<a.err?b:a);
  if(best.err>0.22)return null;
  const x=u0*cell,y=v0*cell,w=(u1-u0+1)*cell,d=(v1-v0+1)*cell;
  const r=v=>Number(v.toFixed(2));
  if(best.kind==='hip')return ["hip",r(x),r(y),r(top),r(w),r(d),r(rise),r(Math.min(w,d)/4)];
  if(best.kind==='wedge')return ["wedge",r(x),r(y),r(top),r(w),r(d),r(rise),best.dir];
  // `gable` puts the ridge along the longer side, so pad that side to choose it.
  return best.axis==='u'
    ? ["gable",r(x),r(y),r(top),r(Math.max(w,d+0.01)),r(Math.min(d,w-0.01)),r(rise)]
    : ["gable",r(x),r(y),r(top),r(Math.min(w,d-0.01)),r(Math.max(d,w+0.01)),r(rise)];
}

/** Plinth, inset mass, corner piers, pilasters and floor bands. */
export function buildFacade({foot,top,floors,bays,origin=0}){
  const parts=[],face=Math.min(0.9,foot/18),plinth=Math.min(2.6,top*0.07);
  const o=origin,end=o+foot;
  const box=(...a)=>parts.push(["box",...a.map(v=>Number(v.toFixed(2)))]);
  box(o,o,0,foot,foot,plinth);
  box(o+face,o+face,plinth,foot-2*face,foot-2*face,top-plinth);
  const pier=Math.min(2.2,foot/7);
  for(const [x,y] of [[o,o],[end-pier,o],[o,end-pier],[end-pier,end-pier]])
    box(x,y,plinth,pier,pier,top-plinth);
  for(let k=1;k<bays;k++){
    const a=o+foot*k/bays-face*0.75,w=face*1.5;
    box(a,o,plinth,w,face,top-plinth);
    box(a,end-face,plinth,w,face,top-plinth);
    box(o,a,plinth,face,w,top-plinth);
    box(end-face,a,plinth,face,w,top-plinth);
  }
  const storey=(top-plinth)/floors;
  for(let f=1;f<floors;f++){
    const z=plinth+f*storey-0.45,d=face*0.8;
    box(o,o,z,foot,d,0.9);
    box(o,end-d,z,foot,d,0.9);
    box(o,o,z,d,foot,0.9);
    box(end-d,o,z,d,foot,0.9);
  }
  box(o-0.6,o-0.6,top,foot+1.2,foot+1.2,Math.min(2.2,top*0.06));
  return parts;
}

export async function facadeRecipes(exportDir,limit){
  exportDir=path.resolve(exportDir);
  const {models}=await draftRecipes(exportDir,limit,'towns');
  const records=JSON.parse(await readFile(path.join(exportDir,'sprites.json')));
  const byId=new Map(records.filter(s=>s.climate===0).map(s=>[s.id,s]));
  const out={},report=[];
  for(const [id,model] of Object.entries(models)){
    const state=model.states[0],m=model.measured;
    const record=byId.get(state.source_sprite);
    const image=decodePNG(await readFile(path.join(exportDir,record.file)));
    const foot=m.footprint,top=m.world_height;
    if(foot<6||top<10){report.push({id,skipped:'příliš malý objekt'});continue;}
    const grid=readGrid(image,record.offset,foot,top*0.86,Math.min(2.6,top*0.07));
    if(!grid){report.push({id,skipped:'nečitelný okenní rastr'});continue;}
    const body=top*0.86;
    const parts=buildFacade({foot,top:body,...grid,origin:Number(((TILE-foot)/2).toFixed(2))});
    const frame={left:Math.min(record.offset[0],-32)-4,top:Math.min(record.offset[1],0)-4,
      width:Math.max(record.offset[0]+image.width,32)-Math.min(record.offset[0],-32)+8,
      height:Math.max(record.offset[1]+image.height,32)-Math.min(record.offset[1],0)+8};
    const groundRecord=byId.get(state.ground_sprite);
    const groundImage=decodePNG(await readFile(path.join(exportDir,groundRecord.file)));
    const mask=spriteMask(image,record.offset,{image:groundImage,offset:groundRecord.offset},frame);
    const roof=carveRoof(mask,frame,Math.round(body),Math.ceil(top+TILE),12);
    parts.push(...roof);
    for(const s of model.states)s.parts=parts;
    model.name=`${model.name.replace(/ · .*$/,'')} · ${grid.floors}×${grid.bays} fasáda`;
    model.measured={...m,floors:grid.floors,bays:grid.bays,roof_parts:roof.length,masses:parts.length};
    out[id]=model;
    report.push({id,...grid,roof:roof.length,parts:parts.length});
  }
  return {models:out,report};
}

if(process.argv[1]&&path.resolve(process.argv[1])===fileURLToPath(import.meta.url)){
  if(process.argv.length<4){console.error('Usage: node web/object-catalog/facade.mjs <native-export> <out.json> [limit]');process.exitCode=1;}
  else{
    const {models,report}=await facadeRecipes(process.argv[2],Number(process.argv[4]||0));
    await writeFile(path.resolve(process.argv[3]),JSON.stringify({format:1,license:'GPL-2.0-only',
      reference:'OpenGFX 8.0 ogfx1_base.grf; window grid counted from the facade',
      authoring:'Počet podlaží a okenních os je spočítaný ze skla na fasádě; z nich se vygenerují pilastry, rohové pilíře a patrové římsy. Okna se nemodelují, leží ve stínu mezi nimi.',
      review_status:'k posouzení',models},null,2)
      .replace(/\[\s*\n\s*"box",\s*\n\s*((?:-?[\d.]+,\s*\n\s*)*-?[\d.]+)\s*\n\s*\]/g,(_,a)=>`["box", ${a.replace(/\s*\n\s*/g,' ')}]`)+'\n');
    const built=report.filter(r=>!r.skipped);
    console.log(`PASS: ${built.length} fasád vygenerováno, ${report.length-built.length} přeskočeno.`);
    for(const r of built.slice(0,10))console.log(`   ${r.id.padEnd(12)} ${r.floors} podlaží × ${r.bays} os, střecha ${r.roof} dílů, celkem ${r.parts} kvádrů`);
  }
}
