// GPL-2.0-only. Step 1 of ADR-016: read the original sprite, do not reconstruct it.
//
// The sprite cannot give the volume — that is settled, and the volume comes from
// the native draw box instead. What it *can* give is everything that lives along
// the picture's own axes: how much of the height is roof, how many window rows
// and columns the facade has, and whether the top is pitched or flat. Those are
// measurements of the drawing, not a reconstruction of a shape, and they are the
// numbers the first draft guessed wrong.
import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG} from './png-rgba.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const exportRoot=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
const art=JSON.parse(fs.readFileSync(path.join(root,'assets/world3d/v2/structures/towns.vox.json'),'utf8'));
const index=new Map(JSON.parse(fs.readFileSync(path.join(exportRoot,'sprites.json'),'utf8')).map(s=>[s.id,s]));
const luma=([r,g,b])=>0.2126*r+0.7152*g+0.0722*b;

export function spriteOf(id){
  const house=art.houses.find(h=>h.id===id);
  const meta=index.get(house.draws[3][6]);
  if(!meta)return null;
  const image=decodePNG(fs.readFileSync(path.join(exportRoot,meta.file)));
  return {...image,id:house.draws[3][6],file:meta.file,offset:meta.offset};
}

/**
 * Where the walls end and the roof starts, measured from the drawing itself.
 *
 * A vertical wall corner draws a vertical silhouette edge, so the wall's own
 * left and right edges are the x values that repeat over the most rows. The
 * longest run of rows holding such an edge is the wall; everything above it is
 * roof. This is a measurement of the picture, not a reconstruction of a shape.
 */
function proportion(image){
  const lo=[],hi=[];
  for(let y=0;y<image.height;y++){
    let a=Infinity,b=-Infinity;
    for(let x=0;x<image.width;x++)if(image.rgba[(y*image.width+x)*4+3]>=250){a=Math.min(a,x);b=Math.max(b,x);}
    lo.push(a);hi.push(b);
  }
  const top=lo.findIndex(Number.isFinite);
  let bottom=lo.length-1;while(bottom>top&&!Number.isFinite(lo[bottom]))bottom--;
  const mode=values=>{
    const seen=new Map();
    for(const v of values)if(Number.isFinite(v))seen.set(v,(seen.get(v)??0)+1);
    return [...seen].sort((a,b)=>b[1]-a[1])[0]?.[0];
  };
  const longest=(values,want)=>{
    let best={from:0,to:-1},from=null;
    for(let y=0;y<=values.length;y++){
      if(values[y]===want&&from===null)from=y;
      else if(values[y]!==want&&from!==null){if(y-1-from>best.to-best.from)best={from,to:y-1};from=null;}
    }
    return best;
  };
  const left=longest(lo,mode(lo)),right=longest(hi,mode(hi));
  const band=(left.to-left.from)>=(right.to-right.from)?left:right;
  const roof_px=band.from-top,wall_px=band.to-band.from;
  return {top,bottom,wall_top:band.from,wall_bottom:band.to,roof_px,wall_px,
    height_px:bottom-top,
    eaves:Number((wall_px/Math.max(1,wall_px+roof_px)).toFixed(3))};
}

export function read(id){
  const house=art.houses.find(h=>h.id===id);
  const image=spriteOf(id);
  if(!image)return null;
  const p=proportion(image);
  if(!p)return null;
  // A floor is nine units in this project already; the rhythm is not measured
  // from the picture, it follows the native height, and the author may pin it.
  const native=house.draws[3][4];
  // How wide the artist drew the building against the width its own box would
  // have. The box stays the limit; this is how much of it the drawing uses.
  const [,,sx,sz]=house.draws[3];
  const box_width=(sx+sz)*2;
  const width_fraction=Number(Math.min(1,image.width/Math.max(1,box_width)).toFixed(3));
  return {root:id,sprite:image.id,file:image.file,sprite_size:[image.width,image.height],
    native_height:native,box_width,width_fraction,...p,
    roof_kind:p.roof_px>=p.wall_px*0.8?'pitched':'flat',
    floors:Math.max(1,Math.min(8,Math.round((native*p.eaves)/9)))};
}

if(import.meta.url===`file://${process.argv[1]}`){
  const recipe=JSON.parse(fs.readFileSync(new URL('./parts-draft-recipes.json',import.meta.url),'utf8'));
  const out={schema:'lowpoly-house-sprite-reading-1',
    note:'Measured from the pinned OpenGFX 8.0 export. Proportion, rhythm and roof kind only; the volume comes from the native draw box, never from here.',
    source:{package:'OpenGFX 8.0',export:'models/v2/OBJECT-CATALOG-20261101/all-export-10'},
    roots:Object.keys(recipe.roots).map(id=>read(Number(id))).filter(Boolean)};
  fs.writeFileSync(new URL('./parts-draft-measured.json',import.meta.url),JSON.stringify(out,null,2)+'\n');
  console.table(out.roots.map(r=>({root:r.root,sprite:r.sprite,px:r.measured_height_px,native:r.native_height,
    roof:r.roof_px,wall:r.wall_px,eaves:r.eaves,kind:r.roof_kind,floors:r.floors,cols:r.columns})));
}
