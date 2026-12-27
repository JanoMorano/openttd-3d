// GPL-2.0-only. First draft of the authored part library under ADR-016.
//
// Nothing here is game geometry. This is the review draft: a named part library,
// a data recipe per archetype (parts-draft-recipes.json) and a flat-colour
// isometric render of four yaws, so the shape language can be judged before any
// of it is migrated into the C++ presenter.
//
// Units are the native draw box's own: sixteenths of a tile in x and z,
// thirty-seconds of a tile in y. Volume is never authored — the footprint, the
// offset on the tile and the height all come from `draws` in towns.vox.json,
// which mirrors _town_draw_tile_data in src/table/town_land.h.
import {readFile,writeFile,mkdir} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import {encodePNG} from './png-rgba.mjs';
import {read,spriteOf} from './parts-draft-read.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));

/* ------------------------------------------------------------------ geometry */

/** One flat-shaded triangle: three vertices, a palette index and a normal. */
const faces=[];
const push=(points,colour)=>{
  const [a,b,c]=points;
  const u=[b[0]-a[0],b[1]-a[1],b[2]-a[2]],v=[c[0]-a[0],c[1]-a[1],c[2]-a[2]];
  // x and z are sixteenths, y thirty-seconds: scale y so normals are geometric.
  const n=[u[1]*2*v[2]-u[2]*v[1]*2,u[2]*v[0]-u[0]*v[2],u[0]*v[1]*2-u[1]*2*v[0]];
  const len=Math.hypot(...n)||1;
  faces.push({points,colour,normal:n.map(k=>k/len)});
};
const tri=(a,b,c,colour)=>push([a,b,c],colour);
const quad=(a,b,c,d,colour)=>{push([a,b,c],colour);push([a,c,d],colour);};

/** A closed axis-aligned box. Every part is built from these and from quads. */
function box(x0,y0,z0,x1,y1,z1,colour){
  if(!(x1>x0&&y1>y0&&z1>z0))return;
  quad([x0,y1,z0],[x1,y1,z0],[x1,y1,z1],[x0,y1,z1],colour); // top
  quad([x0,y0,z1],[x1,y0,z1],[x1,y0,z0],[x0,y0,z0],colour); // bottom
  quad([x0,y0,z0],[x1,y0,z0],[x1,y1,z0],[x0,y1,z0],colour);
  quad([x1,y0,z1],[x0,y0,z1],[x0,y1,z1],[x1,y1,z1],colour);
  quad([x0,y0,z1],[x0,y0,z0],[x0,y1,z0],[x0,y1,z1],colour);
  quad([x1,y0,z0],[x1,y0,z1],[x1,y1,z1],[x1,y1,z0],colour);
}

/* --------------------------------------------------------------- part library */
//
// Every part takes the resolved footprint it must fill and returns closed
// volumes or flat panels. A part never decides its own height: it is told.

const PARTS={
  /** Podnož: a low skirt one unit wider than the mass, so the wall has a base. */
  plinth:({f,to,grow=1,c}) => box(f.x0-grow,0,f.z0-grow,f.x1+grow,to,f.z1+grow,c.plinth),

  /** The mass itself. */
  wall:({f,from,to,c,colour}) => box(f.x0,from,f.z0,f.x1,to,f.z1,colour?c[colour]:c.wall),

  /** Flat window panes in one rhythm on all four faces, two triangles each. */
  windows:({f,from,to,columns=2,c}) => {
    const floors=Math.max(1,Math.min(8,Math.round((to-from)/9)));
    const span=(to-from)/floors;
    for(const side of [0,1,2,3]){
      const alongX=side<2;
      const lo=alongX?f.x0:f.z0,hi=alongX?f.x1:f.z1;
      const plane=(side%2)?(alongX?f.z1:f.x1):(alongX?f.z0:f.x0);
      const face=plane+((side%2)?0.4:-0.4);
      const cols=Math.max(1,Math.min(columns,Math.floor((hi-lo)/4)));
      const wide=Math.min(4.5,(hi-lo)/(cols*1.9)),gap=((hi-lo)-cols*wide)/(cols+1);
      for(let level=0;level<floors;level++)for(let col=0;col<cols;col++){
        const a=lo+gap*(col+1)+wide*col,b=a+wide;
        const y0=from+level*span+span*0.24,y1=y0+span*0.44;
        if(alongX&&side%2)quad([a,y0,face],[b,y0,face],[b,y1,face],[a,y1,face],c.window);
        else if(alongX)quad([b,y0,face],[a,y0,face],[a,y1,face],[b,y1,face],c.window);
        else if(side%2)quad([face,y0,b],[face,y0,a],[face,y1,a],[face,y1,b],c.window);
        else quad([face,y0,a],[face,y0,b],[face,y1,b],[face,y1,a],c.window);
      }
    }
  },

  /** One door on the z0 face, so the house has a front. */
  door:({f,width=4,height=7,c}) => {
    const m=(f.x0+f.x1)/2,face=f.z0-0.4;
    quad([m+width/2,1,face],[m-width/2,1,face],[m-width/2,1+height,face],[m+width/2,1+height,face],c.door);
  },

  /** A shop or loading band that wraps the ground floor. */
  shopfront:({f,from,to,c,colour}) => {
    const k=colour?c[colour]:c.window;
    quad([f.x1,from,f.z0-0.4],[f.x0,from,f.z0-0.4],[f.x0,to,f.z0-0.4],[f.x1,to,f.z0-0.4],k);
    quad([f.x0,from,f.z1+0.4],[f.x1,from,f.z1+0.4],[f.x1,to,f.z1+0.4],[f.x0,to,f.z1+0.4],k);
    quad([f.x0-0.4,from,f.z0],[f.x0-0.4,from,f.z1],[f.x0-0.4,to,f.z1],[f.x0-0.4,to,f.z0],k);
    quad([f.x1+0.4,from,f.z1],[f.x1+0.4,from,f.z0],[f.x1+0.4,to,f.z0],[f.x1+0.4,to,f.z1],k);
  },

  /** Korunní římsa, or a balcony band halfway up. A real volume, not a panel. */
  band:({f,at,height=1.5,grow=1,c,colour='trim'}) =>
    box(f.x0-grow,at-height,f.z0-grow,f.x1+grow,at,f.z1+grow,c[colour]),

  /** Sedlová střecha: two slopes with an overhang, closed by two gable walls. */
  gable:({f,from,to,overhang=1.5,along='auto',c}) => {
    const alongX=along==='auto'?(f.x1-f.x0)>=(f.z1-f.z0):along==='x';
    const a0=f.x0-overhang,a1=f.x1+overhang,b0=f.z0-overhang,b1=f.z1+overhang;
    if(alongX){
      const m=(f.z0+f.z1)/2;
      quad([a1,from,b0],[a0,from,b0],[a0,to,m],[a1,to,m],c.roof);
      quad([a0,from,b1],[a1,from,b1],[a1,to,m],[a0,to,m],c.roof);
      tri([f.x0,from,f.z0],[f.x0,from,f.z1],[f.x0,to,m],c.wall);
      tri([f.x1,from,f.z1],[f.x1,from,f.z0],[f.x1,to,m],c.wall);
      box(a0,from-0.6,b0,a1,from,b0+0.8,c.roof);box(a0,from-0.6,b1-0.8,a1,from,b1,c.roof);
    }else{
      const m=(f.x0+f.x1)/2;
      quad([a0,from,b0],[a0,from,b1],[m,to,b1],[m,to,b0],c.roof);
      quad([a1,from,b1],[a1,from,b0],[m,to,b0],[m,to,b1],c.roof);
      tri([f.x1,from,f.z0],[f.x0,from,f.z0],[m,to,f.z0],c.wall);
      tri([f.x0,from,f.z1],[f.x1,from,f.z1],[m,to,f.z1],c.wall);
      box(a0,from-0.6,b0,a0+0.8,from,b1,c.roof);box(a1-0.8,from-0.6,b0,a1,from,b1,c.roof);
    }
  },

  /** Valbová střecha: four slopes meeting on a short ridge. */
  hip:({f,from,to,overhang=1.5,ridge_fraction=0.4,c}) => {
    const a0=f.x0-overhang,a1=f.x1+overhang,b0=f.z0-overhang,b1=f.z1+overhang;
    const alongX=(f.x1-f.x0)>=(f.z1-f.z0);
    const mx=(a0+a1)/2,mz=(b0+b1)/2;
    const half=(alongX?(a1-a0):(b1-b0))*ridge_fraction/2;
    const r0=alongX?[mx-half,to,mz]:[mx,to,mz-half];
    const r1=alongX?[mx+half,to,mz]:[mx,to,mz+half];
    quad([a1,from,b0],[a0,from,b0],r0,r1,c.roof);
    quad([a0,from,b1],[a1,from,b1],r1,r0,c.roof);
    tri([a0,from,b0],[a0,from,b1],r0,c.roof);
    tri([a1,from,b1],[a1,from,b0],r1,c.roof);
    box(a0,from-0.6,b0,a1,from,b0+0.8,c.roof);box(a0,from-0.6,b1-0.8,a1,from,b1,c.roof);
  },

  /** Atika: the rim of a flat roof, four thin walls, so the roof reads as flat. */
  parapet:({f,at,height=2,grow=1,c}) => {
    const t=1.2,a0=f.x0-grow,a1=f.x1+grow,b0=f.z0-grow,b1=f.z1+grow;
    box(a0,at,b0,a1,at+height,b0+t,c.roof);box(a0,at,b1-t,a1,at+height,b1,c.roof);
    box(a0,at,b0+t,a0+t,at+height,b1-t,c.roof);box(a1-t,at,b0+t,a1,at+height,b1-t,c.roof);
    box(a0+t,at,b0+t,a1-t,at+0.8,b1-t,c.roof);
  },

  /** Nástavba: the lift house every flat roof needs to stop reading as a slab. */
  penthouse:({f,from,to,c}) => box(f.x0,from,f.z0,f.x1,to,f.z1,c.roof),

  /** Komín. It straddles the ridge line, so it never floats over a slope. */
  chimney:({f,from,to,size=3,at,c}) => {
    const x=at?at[0]:(f.x0+f.x1)/2-size/2,z=at?at[1]:(f.z0+f.z1)/2-size/2;
    box(x,from,z,x+size,to,z+size,c.roof);
  },

  /** Jehlanová čepice věže: four triangles to one apex, closed underneath. */
  pyramid:({f,from,to,c}) => {
    const apex=[(f.x0+f.x1)/2,to,(f.z0+f.z1)/2];
    tri([f.x1,from,f.z0],[f.x0,from,f.z0],apex,c.roof);
    tri([f.x0,from,f.z1],[f.x1,from,f.z1],apex,c.roof);
    tri([f.x0,from,f.z0],[f.x0,from,f.z1],apex,c.roof);
    tri([f.x1,from,f.z1],[f.x1,from,f.z0],apex,c.roof);
    quad([f.x0,from,f.z0],[f.x1,from,f.z0],[f.x1,from,f.z1],[f.x0,from,f.z1],c.roof);
  },

  /** Špice. */
  spire:({f,from,to,size=1.5,c}) => {
    const mx=(f.x0+f.x1)/2,mz=(f.z0+f.z1)/2;
    box(mx-size/2,from,mz-size/2,mx+size/2,to,mz+size/2,c.roof);
  },

  /** Markýza nad vstupem: a sloping plate with an underside. */
  canopy:({f,at,depth=3,drop=1.5,c}) => {
    const x0=f.x0+1,x1=f.x1-1,z=f.z0,out=z-depth;
    quad([x1,at,z],[x0,at,z],[x0,at-drop,out],[x1,at-drop,out],c.roof);
    quad([x0,at-0.8,z],[x1,at-0.8,z],[x1,at-drop-0.8,out],[x0,at-drop-0.8,out],c.trim);
    box(x0,at-drop-0.8,out,x1,at-drop,out+0.6,c.trim);
  },

  /** Svislé pilastry: what makes a glass wall read as a tower and not a block. */
  piers:({f,from,to,count=3,width=1.5,grow=0.6,c}) => {
    const out=Math.min(0.6,grow);
    for(let i=0;i<count;i++){
      const x=f.x0+(f.x1-f.x0)*(i+1)/(count+1)-width/2;
      box(x,from,f.z0-out,x+width,to,f.z0,c.wall);
      box(x,from,f.z1,x+width,to,f.z1+out,c.wall);
      const z=f.z0+(f.z1-f.z0)*(i+1)/(count+1)-width/2;
      box(f.x0-out,from,z,f.x0,to,z+width,c.wall);
      box(f.x1,from,z,f.x1+out,to,z+width,c.wall);
    }
  },
};

/* ------------------------------------------------------------------- recipes */

/**
 * Values below one are fractions of the native height; one and above are units,
 * so `from: 1` is one unit off the ground and never the whole height. Reaching
 * the top is said by name: the anchor `top`.
 */
const resolve=(v,h,anchors)=>{
  if(typeof v==='string'){
    const a=v==='top'?1:anchors[v];
    if(a===undefined)throw new Error(`Unknown anchor ${v}`);
    return a*h;
  }
  return v<1?v*h:v;
};

function build(recipe,archetype,native,colours,anchors=archetype.anchors??{},autoInset=0){
  faces.length=0;
  const {x0,z0,x1,z1,h}=native;
  const c={wall:native.wall,roof:native.roof,...Object.fromEntries(
    Object.entries(recipe.palette_roles).map(([k,v])=>[k,v]))};
  // The pale ground diamond is the native footprint, drawn so the eye can
  // check the model stays inside the box the game prescribes.
  quad([x0,0,z0],[x1,0,z0],[x1,0,z1],[x0,0,z1],-1);
  for(const step of archetype.steps){
    const part=PARTS[step.part];
    if(!part)throw new Error(`Unknown part ${step.part}`);
    // The native box says how much room there is; the drawing says how much of
    // it the building actually uses. A recipe only pins an inset where the part
    // needs one of its own, such as a lift house set back from the parapet.
    const inset=step.inset??autoInset;
    const f=step.box
      ?{x0:x0+step.box[0],z0:z0+step.box[1],x1:x0+step.box[2],z1:z0+step.box[3]}
      :{x0:x0+inset,z0:z0+inset,x1:x1-inset,z1:z1-inset};
    // Nothing may leave the native box, so an overhang, a grow or a canopy is
    // never deeper than the inset it was given. The recipe states intent; the
    // box decides how much of it fits.
    const fit=v=>v===undefined?v:Math.min(v,inset);
    part({...step,f,c,overhang:fit(step.overhang),grow:fit(step.grow),depth:fit(step.depth),
      from:step.from===undefined?0:resolve(step.from,h,anchors),
      to:step.to===undefined?h:resolve(step.to,h,anchors),
      at:step.at===undefined?undefined:(Array.isArray(step.at)?step.at.map((v,i)=>v+(i?z0:x0)):resolve(step.at,h,anchors))});
  }
  return faces.map(f=>({...f,points:f.points.map(p=>[...p])}));
}

/* ------------------------------------------------------------------ rendering */

const LIGHT=(()=>{const v=[-0.55,0.78,-0.32],l=Math.hypot(...v);return v.map(k=>k/l);})();

/** Quarter turns about the footprint centre; the footprint itself swaps sides. */
function turn([x,y,z],a,w,d){
  const u=x-w/2,v=z-d/2;
  switch(((a%4)+4)%4){
    case 1:return [d/2+v,y,w/2-u];
    case 2:return [w/2-u,y,d/2-v];
    case 3:return [d/2-v,y,w/2+u];
    default:return [x,y,z];
  }
}
const turnNormal=([x,y,z],a)=>{
  switch(((a%4)+4)%4){
    case 1:return [z,y,-x];
    case 2:return [-x,y,-z];
    case 3:return [-z,y,x];
    default:return [x,y,z];
  }
};

const BACKGROUND=[236,234,228];
const GROUND=[205,208,199];

function frameOf(model,w,d){
  let left=Infinity,top=Infinity,right=-Infinity,bottom=-Infinity;
  for(const a of [0,1,2,3])for(const face of model)for(const p of face.points){
    const [x,y,z]=turn(p,a,w,d);
    left=Math.min(left,(x-z)*2);right=Math.max(right,(x-z)*2);
    top=Math.min(top,x+z-y);bottom=Math.max(bottom,x+z-y);
  }
  const pad=3;
  return {left:Math.floor(left)-pad,top:Math.floor(top)-pad,
    width:Math.ceil(right-left)+pad*2,height:Math.ceil(bottom-top)+pad*2};
}

function view(model,frame,palette,{azimuth=0,w,d}={}){
  const rgba=Buffer.alloc(frame.width*frame.height*4);
  for(let i=0;i<frame.width*frame.height;i++){
    rgba.set(BACKGROUND,i*4);rgba[i*4+3]=255;
  }
  const depth=new Float64Array(frame.width*frame.height).fill(-Infinity);
  for(const face of model){
    const turned=face.points.map(p=>turn(p,azimuth,w,d));
    const screen=turned.map(([x,y,z])=>[(x-z)*2-frame.left,x+z-y-frame.top,x+z+2*y]);
    const n=turnNormal(face.normal,azimuth);
    // The camera ray is (1,1,1) in these units, so a face turned away from it is
    // never seen. Without this a window pane shows through the wall behind it.
    if(face.colour>=0&&n[0]+n[1]+n[2]<=1e-6)continue;
    const lit=Math.max(0,n[0]*LIGHT[0]+n[1]*LIGHT[1]+n[2]*LIGHT[2]);
    const shade=0.42+0.58*lit;
    const base=face.colour<0?GROUND:palette[face.colour];
    const colour=face.colour<0?base:base.slice(0,3).map(k=>Math.round(k*shade));
    const p=screen;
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
      depth[at]=z;rgba.set(colour,at*4);rgba[at*4+3]=255;
    }
  }
  return {...frame,rgba};
}

/* --------------------------------------------------------------- contact sheet */

const GLYPHS={
  A:'###|#.#|###|#.#|#.#',B:'##.|#.#|##.|#.#|###',C:'###|#..|#..|#..|###',
  D:'##.|#.#|#.#|#.#|##.',E:'###|#..|##.|#..|###',F:'###|#..|##.|#..|#..',
  G:'###|#..|#.#|#.#|###',H:'#.#|#.#|###|#.#|#.#',I:'###|.#.|.#.|.#.|###',
  J:'###|..#|..#|#.#|###',K:'#.#|#.#|##.|#.#|#.#',L:'#..|#..|#..|#..|###',
  M:'#.#|###|###|#.#|#.#',N:'##.|#.#|#.#|#.#|#.#',O:'###|#.#|#.#|#.#|###',
  P:'###|#.#|###|#..|#..',Q:'###|#.#|###|..#|..#',R:'###|#.#|##.|#.#|#.#',
  S:'###|#..|###|..#|###',T:'###|.#.|.#.|.#.|.#.',U:'#.#|#.#|#.#|#.#|###',
  V:'#.#|#.#|#.#|#.#|.#.',W:'#.#|#.#|###|###|#.#',X:'#.#|#.#|.#.|#.#|#.#',
  Y:'#.#|#.#|###|.#.|.#.',Z:'###|..#|.#.|#..|###',
  0:'###|#.#|#.#|#.#|###',1:'.#.|.#.|.#.|.#.|.#.',2:'###|..#|###|#..|###',
  3:'###|..#|###|..#|###',4:'#.#|#.#|###|..#|..#',5:'###|#..|###|..#|###',
  6:'###|#..|###|#.#|###',7:'###|..#|..#|..#|..#',8:'###|#.#|###|#.#|###',
  9:'###|#.#|###|..#|###',
  '-':'...|...|###|...|...',' ':'...|...|...|...|...',
  '/':'..#|..#|.#.|#..|#..','.':'...|...|...|...|.#.',':':'...|.#.|...|.#.|...',
};

/** 3x5 bitmap text, so the sheet says what is on it without a legend. */
function text(image,string,atX,atY,scale=2,ink=[70,74,78]){
  let x=atX;
  for(const ch of string.toUpperCase()){
    const glyph=GLYPHS[ch]??GLYPHS[' '];
    glyph.split('|').forEach((row,ry)=>[...row].forEach((cell,rx)=>{
      if(cell!=='#')return;
      for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++){
        const px=x+rx*scale+dx,py=atY+ry*scale+dy;
        if(px<0||py<0||px>=image.width||py>=image.height)return;
        image.rgba.set(ink,(py*image.width+px)*4);image.rgba[(py*image.width+px)*4+3]=255;
      }
    }));
    x+=4*scale;
  }
}

function blank(width,height){
  const rgba=Buffer.alloc(width*height*4);
  for(let i=0;i<width*height;i++){rgba.set(BACKGROUND,i*4);rgba[i*4+3]=255;}
  return {width,height,rgba};
}

function paste(target,image,atX,atY){
  for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
    const s=(y*image.width+x)*4,px=atX+x,py=atY+y;
    if(px<0||py<0||px>=target.width||py>=target.height)continue;
    image.rgba.copy(target.rgba,(py*target.width+px)*4,s,s+4);
  }
}

function enlarge({width,height,rgba},scale){
  const w=width*scale,h=height*scale,out=Buffer.alloc(w*h*4);
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const s=(Math.floor(y/scale)*width+Math.floor(x/scale))*4;
    rgba.copy(out,(y*w+x)*4,s,s+4);
  }
  return {width:w,height:h,rgba:out};
}

/* ------------------------------------------------------------------------ main */

const BUDGET=300;

const art=JSON.parse(await readFile(`${root}assets/world3d/v2/structures/towns.vox.json`,'utf8'));
const recipe=JSON.parse(await readFile(new URL('./parts-draft-recipes.json',import.meta.url),'utf8'));
const palette=art.colours;
const out=`${root}build/v2/PARTS-DRAFT-20261108`;
await mkdir(out,{recursive:true});

/** The native box: union of every part record of this root, finished stage. */
function nativeBox(rootId){
  const parts=art.houses.filter(h=>h.root===rootId);
  const first=parts.find(h=>h.id===rootId);
  let x0=Infinity,z0=Infinity,x1=-Infinity,z1=-Infinity,h=0;
  for(const p of parts){
    const [dx,dz,sx,sz,height]=p.draws[3];
    const ox=p.part[0]*16,oz=p.part[1]*16;
    x0=Math.min(x0,ox+dx);z0=Math.min(z0,oz+dz);
    x1=Math.max(x1,ox+dx+sx);z1=Math.max(z1,oz+dz+sz);
    h=Math.max(h,height);
  }
  return {x0,z0,x1,z1,h,wall:first.wall,roof:first.roof,
    w:first.size[0]*16,d:first.size[1]*16,family:first.family};
}

const rows=[],report=[];
for(const [id,name] of Object.entries(recipe.roots)){
  const rootId=Number(id);
  const archetype=recipe.archetypes[name];
  const native=nativeBox(rootId);
  // ADR-016 step 1: the proportion comes from the original drawing, not from
  // the author's guess. Only the anchor moves; the volume is still the box.
  const measured=read(rootId);
  const anchors={...archetype.anchors};
  if(measured){
    if(anchors.eaves!==undefined)anchors.eaves=Math.max(0.2,Math.min(0.85,measured.eaves));
    if(anchors.head!==undefined)anchors.head=Math.max(0.6,Math.min(0.96,measured.eaves));
  }
  const side=Math.min(native.x1-native.x0,native.z1-native.z0);
  // One unit is always kept, so a window pane and a cornice have somewhere to sit.
  const autoInset=measured?Math.max(1,Math.round(side*(1-measured.width_fraction)/2*2)/2):2;
  const model=build(recipe,archetype,native,palette,anchors,autoInset);
  const built=model.filter(f=>f.colour>=0);

  // ADR-016 bod 2: the model lives inside the box the game prescribes.
  let over=0,tallest=0;
  for(const f of built)for(const [x,y,z] of f.points){
    tallest=Math.max(tallest,y);
    if(y>native.h+1e-6||y<-1e-6||x<-1e-6||z<-1e-6||x>native.w+1e-6||z>native.d+1e-6)over++;
  }
  report.push({root:rootId,archetype:name,triangles:built.length,
    sprite:measured?.sprite,measured_eaves:measured?.eaves,measured_roof_kind:measured?.roof_kind,
    measured_width_fraction:measured?.width_fraction,auto_inset:autoInset,
    recipe_roof:archetype.steps.some(s=>s.part==='gable'||s.part==='hip')?'pitched':'flat',
    native_box:[native.x0,native.z0,native.x1-native.x0,native.z1-native.z0,native.h],
    tallest:Number(tallest.toFixed(2)),outside_native_box:over,
    within_budget:built.length<=BUDGET});

  const frame=frameOf(model,native.w,native.d);
  const views=[0,1,2,3].map(azimuth=>enlarge(view(model,frame,palette,{azimuth,w:native.w,d:native.d}),2));
  // The original sprite sits first in every row: the model is judged against
  // the drawing, side by side, not against a number.
  const sprite=spriteOf(rootId);
  const cells=[];
  if(sprite){
    const flat=blank(sprite.width,sprite.height);
    for(let i=0;i<sprite.width*sprite.height;i++)
      if(sprite.rgba[i*4+3]>=128){flat.rgba.set(sprite.rgba.subarray(i*4,i*4+3),i*4);flat.rgba[i*4+3]=255;}
    cells.push(enlarge(flat,2));
  }
  cells.push(...views);
  const gap=10,label=16;
  const height=Math.max(...cells.map(c=>c.height));
  const row=blank(cells.reduce((n,c)=>n+c.width+gap,0)-gap,height+label);
  let atX=0;
  for(const cell of cells){paste(row,cell,atX,label+height-cell.height);atX+=cell.width+gap;}
  text(row,`ROOT ${rootId} ${name} ${built.length} TRI H${native.h} SPRITE ${measured?.sprite??'-'} EAVES ${measured?.eaves??'-'} WIDTH ${measured?.width_fraction??'-'} ${measured?.roof_kind??''}`,0,4,2);
  rows.push(row);
  await writeFile(`${out}/${String(rootId).padStart(3,'0')}-${name}.png`,encodePNG(row));
}

const gap=10;
const sheet=blank(Math.max(...rows.map(r=>r.width))+16,rows.reduce((n,r)=>n+r.height+gap,0)+30);
let at=22;
text(sheet,'ADR-016 DRAFT 3 - PROPORTION READ FROM THE SPRITE - SPRITE FIRST - 2026-11-08',8,6,2);
for(const row of rows){paste(sheet,row,8,at);at+=row.height+gap;}
await writeFile(`${out}/archetypes-sheet.png`,encodePNG(sheet));
await writeFile(`${out}/report.json`,JSON.stringify({budget:BUDGET,rows:report},null,2)+'\n');

console.table(report.map(r=>({root:r.root,archetype:r.archetype,tri:r.triangles,
  box:r.native_box.join('/'),tallest:r.tallest,outside:r.outside_native_box,ok:r.within_budget})));
console.log(`sheet ${sheet.width}x${sheet.height} -> ${out}/archetypes-sheet.png`);
