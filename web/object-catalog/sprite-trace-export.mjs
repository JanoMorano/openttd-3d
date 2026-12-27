// GPL-2.0-only. Export of a traced house into the catalog's proposal format.
//
// The traced solid (sprite-trace.mjs) becomes a proposal bundle the catalog
// server already serves: phase/native model JSON with positions, normals, uv0
// and indices in tile units, one atlas of de-sheared source pixels, an OBJ per
// model and a manifest with provenance. Nothing here is invented: every face
// the drawing shows carries its own pixels, every other face carries its
// opposite's mirrored and is listed as borrowed.
//
// Units: the engine (town_presenter.cpp:48) maps a native draw box to a tile as
// x/32 half-units and y/32, i.e. one horizontal unit is 1/16 tile and one
// vertical unit is 1/32 tile. The catalog uses the same tile units.
import fs from 'node:fs';
import path from 'node:path';
import {createHash} from 'node:crypto';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG} from './png-rgba.mjs';
import {wavefrontOBJ} from './wavefront.mjs';
import {skin,mend,authentic,project} from './sprite-skin-prototype.mjs';
import {TRACES,STATE_TRACES,ALTERNATE_HOUSE_TRACES,build,snap,maskOf,iou,skinVisible,borrowSkin,closedMask,fillTexture,withPosts,scaffoldParts,surfaceAt} from './sprite-trace.mjs';

const root=fileURLToPath(new URL('../../',import.meta.url));
const exportRoot=path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10');
const records=JSON.parse(fs.readFileSync(path.join(exportRoot,'sprites.json'),'utf8'));
const art=JSON.parse(fs.readFileSync(path.join(root,'assets/world3d/v2/structures/towns.vox.json'),'utf8'));
const sha=b=>createHash('sha256').update(b).digest('hex');
const S=8;          // nearest upscale in the atlas, as the other proposals use
const PAD=1;        // texels of replicated border around each face in the atlas

function loadSprite(id,climate=0){
  const meta=records.find(r=>r.id===id&&r.climate===climate);
  if(!meta)throw new Error(`sprite ${id} missing from export`);
  const bytes=fs.readFileSync(path.join(exportRoot,meta.file));
  return {...decodePNG(bytes),id,meta,bytes};
}

/** Fill selected texels with a 4×4 swatch of original source pixels. */
function fillSourceSwatch(texture,source,coordinates,replace=(rgba,at)=>!rgba[at+3]){
  const swatch=coordinates.map(([x,y])=>{
    const offset=(y*source.width+x)*4;
    return source.rgba.subarray(offset,offset+4);
  });
  const {rgba,width,height}=texture;
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const offset=(y*width+x)*4;
    if(replace(rgba,offset))rgba.set(swatch[Math.floor(y/2)%4*4+Math.floor(x/2)%4],offset);
  }
}

// The House-95 roof projection also samples light grey antenna pixels.
// Complete those patches with nearby blue roof texels.
function extendBlueRoof({width,height,rgba,open}){
  const sheet=[];
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const at=(y*width+x)*4,[r,g,b,a]=rgba.subarray(at,at+4);
    if(a===255&&b>Math.max(g+20,r*1.35))sheet.push({x,y,at});
  }
  if(!sheet.length)return;
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const pixel=y*width+x,at=pixel*4;
    const [r,g,b,a]=rgba.subarray(at,at+4);
    const metal=r>=35&&Math.max(r,g,b)-Math.min(r,g,b)<12;
    if(open[pixel]||(a&&!metal))continue;
    let nearest=null,best=Infinity;
    for(const donor of sheet){
      const distance=(donor.x-x)**2+(donor.y-y)**2;
      if(distance<best){nearest=donor;best=distance;}
    }
    rgba.copy(rgba,at,nearest.at,nearest.at+4);
  }
}

function joinRearSeam(quads,sprite,[target,source]){
  const face=quads.find(q=>q.kind===target),neighbor=quads.find(q=>q.kind===source);
  const {width,height,rgba:old}=face.texture,donor=neighbor.texture;
  const rgba=Buffer.from(old),palette=[];
  for(let i=0;i<sprite.rgba.length;i+=4){
    if(sprite.rgba[i+3]===255)palette.push(sprite.rgba.subarray(i,i+4));
  }
  for(let y=0;y<height;y++){
    const donorRow=Math.floor((y+.5)*donor.height/height);
    const at=(donorRow*donor.width+donor.width-1)*4;
    const edge=donor.rgba.subarray(at,at+4);
    rgba.set(edge,y*width*4);
    for(let x=1;x<3;x++){
      const pixel=(y*width+x)*4;
      const blend=edge.subarray(0,3).map((value,c)=>Math.round((value*(3-x)+old[pixel+c]*x)/3));
      const distance=colour=>blend.reduce((sum,value,c)=>sum+(value-colour[c])**2,0);
      const closest=palette.reduce((best,colour)=>distance(colour)<distance(best)?colour:best);
      rgba.set(closest,pixel);
    }
  }
  face.texture={...face.texture,rgba};
  face.borrow_mode='adjacent-facade-with-seam';
  face.borrowed_surfaces=[...new Set([...face.borrowed_surfaces,...neighbor.borrowed_surfaces])];
}

function fillFromDonor(texture,donor,mirror){
  const {width,height,rgba,open}=texture;
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const pixel=y*width+x,at=pixel*4;
    if(rgba[at+3]||open[pixel])continue;
    const column=Math.floor((x+.5)*donor.width/width);
    const u=mirror?donor.width-1-column:column;
    const v=Math.floor((y+.5)*donor.height/height);
    const src=(v*donor.width+u)*4;
    donor.rgba.copy(rgba,at,src,src+4);
  }
  fillTexture(texture);
}

function mirroredSurface(target,donors,fullWidth=false){
  const span=({corners:[a,b]})=>Math.hypot(b[0]-a[0],(b[1]-a[1])/2,b[2]-a[2]);
  const {height}=donors[0].texture;
  let sourceWidth=0;
  const strips=donors.map(({texture})=>{
    const strip={texture,start:sourceWidth};
    sourceWidth+=texture.width;
    return strip;
  });
  const sourceSpan=donors.reduce((total,{face})=>total+span(face),0);
  const width=fullWidth?sourceWidth:Math.min(sourceWidth,Math.max(1,Math.round(sourceWidth*span(target)/sourceSpan)));
  const left=Math.floor((sourceWidth-width)/2),pixels=Buffer.alloc(width*height*4);
  const triangular=target.corners.length===3;
  for(let y=0;y<height;y++){
    // UV triangles place their apex at (1,1). Reflect each row about the
    // midpoint of its two sloped edges so that the apex stays on the ridge.
    const shift=triangular?Math.floor((y+.5)*width/height+.5):0;
    for(let x=0;x<width;x++){
      const u=left+Math.min(width-1,width-1-x+shift);
      const {texture,start}=strips.findLast(strip=>strip.start<=u);
      const v=Math.floor((y+.5)*texture.height/height),at=(v*texture.width+u-start)*4;
      texture.rgba.copy(pixels,(y*width+x)*4,at,at+4);
    }
  }
  return {width,height,rgba:pixels};
}

function registerFacade(target,donor,texture){
  const [a,b]=donor.corners,[left,right]=target.corners;
  const dx=b[0]-a[0],dz=b[2]-a[2],lengthSquared=dx*dx+dz*dz;
  const along=p=>((p[0]-a[0])*dx+(p[2]-a[2])*dz)/lengthSquared;
  const start=along(left),end=along(right),{width:sourceWidth,height}=texture;
  const width=Math.max(1,Math.round(sourceWidth*Math.abs(end-start)));
  const rgba=Buffer.alloc(width*height*4);
  for(let x=0;x<width;x++){
    const sourceX=Math.max(0,Math.min(sourceWidth-1,Math.floor(sourceWidth*(start+(end-start)*(x+.5)/width))));
    for(let y=0;y<height;y++){
      const offset=(y*sourceWidth+sourceX)*4;
      texture.rgba.copy(rgba,(y*width+x)*4,offset,offset+4);
    }
  }
  return {width,height,rgba};
}

function continueRearFacade(quads,{source,bayStart,bayWidth,faces}){
  const donor=quads.find(q=>q.kind===source);
  const pattern=donor.texture.rgba;
  let column=0;
  // Continue the same full-height window bay across adjacent atlas pages.
  for(const kind of faces){
    const face=quads.find(q=>q.kind===kind),{rgba,width,height}=face.texture;
    for(let x=0;x<width;x++,column++)for(let y=0;y<height;y++){
      const sample=(y*donor.texture.width+bayStart+column%bayWidth)*4;
      pattern.copy(rgba,(y*width+x)*4,sample,sample+4);
    }
    face.borrowed_from=donor.borrowed_from;
    face.borrowed_surfaces=donor.borrowed_surfaces;
    face.borrow_mode='continued-facade-bay';
  }
}

/**
 * Faces of a traced solid (a house or a construction state) with their
 * textures; unseen faces borrow. The silhouette is the drawing's outline with
 * its holes closed unless the trace says the holes are bare ground; enclosed
 * transparent pixels become openings in the faces.
 */
export function joinSprites(layers){
  if(layers.length===1)return layers[0].sprite;
  const left=Math.min(...layers.map(({sprite,dx})=>sprite.meta.offset[0]+dx));
  const top=Math.min(...layers.map(({sprite,dy})=>sprite.meta.offset[1]+dy));
  const width=Math.max(...layers.map(({sprite,dx})=>sprite.meta.offset[0]+dx+sprite.width))-left;
  const height=Math.max(...layers.map(({sprite,dy})=>sprite.meta.offset[1]+dy+sprite.height))-top;
  const rgba=Buffer.alloc(width*height*4), owners=new Uint8Array(width*height);
  for(const [i,{sprite,dx,dy}] of layers.entries()){
    const ox=sprite.meta.offset[0]+dx-left,oy=sprite.meta.offset[1]+dy-top;
    for(let y=0;y<sprite.height;y++)for(let x=0;x<sprite.width;x++){
      const from=(y*sprite.width+x)*4,to=(y+oy)*width+x+ox;
      if(!sprite.rgba[from+3])continue;
      rgba.set(sprite.rgba.subarray(from,from+4),to*4);owners[to]=i+1;
    }
  }
  return {id:layers[0].sprite.id,meta:{offset:[left,top]},width,height,rgba,layers,
    owner(px,py){return px>=0&&px<width&&py>=0&&py<height?layers[owners[py*width+px]-1]:undefined;}};
}

function parcelMask(tiles,frame,climate){
  const bare=loadSprite(3924,climate);
  const mask=maskOf(tiles.map(({x,z})=>tileQuad(x,z)),frame);
  for(const {x,z} of tiles){
    const ox=bare.meta.offset[0]+2*(x-z)-frame.left,oy=bare.meta.offset[1]+x+z-frame.top;
    for(let row=0;row<bare.height;row++)for(let col=0;col<bare.width;col++){
      const px=col+ox,py=row+oy;
      if(px>=0&&px<frame.width&&py>=0&&py<frame.height&&bare.rgba[(row*bare.width+col)*4+3]>=250)
        mask[py*frame.width+px]=1;
    }
  }
  return mask;
}

function texturedSolid(trace,tiles=[{x:0,z:0}],load=loadSprite,composite){
  const layers=ids=>tiles.flatMap(({x,z},i)=>ids[i]?[{sprite:load(ids[i],trace.climate??0),dx:2*(x-z),dy:x+z}]:[]);
  const sprite=composite??joinSprites(layers([trace.sprite,trace.pairedSprite]));
  const frameOf=s=>({left:s.meta.offset[0],top:s.meta.offset[1],width:s.width,height:s.height});
  const opacity=s=>Uint8Array.from({length:s.width*s.height},(_,i)=>s.rgba[i*4+3]>=250?1:0);
  const raw=opacity(sprite);
  const ground=trace.holes==='ground';
  const want=ground?raw:closedMask(raw,sprite.width,sprite.height);
  const pixels=want.reduce((a,b)=>a+b,0);
  const openings=pixels?1-raw.reduce((a,b)=>a+b,0)/pixels:0;
  const frame=frameOf(sprite);
  const original=trace.geometrySprite?load(trace.geometrySprite,trace.climate??0):sprite;
  const originalFrame=frameOf(original),originalMask=original===sprite?want:closedMask(opacity(original),original.width,original.height);
  const guide=trace.guideSprite?joinSprites(layers([trace.guideSprite,trace.guidePair])):null;
  const read=trace.read(original.meta.offset,original,guide);
  const floorMask=trace.terrain?parcelMask(tiles,originalFrame,trace.climate):null;
  const measure=(mask,excluded)=>excluded?mask.map((v,i)=>excluded[i]?0:v):mask;
  const snapped=trace.scaffold?read:snap(read,trace,measure(originalMask,floorMask),originalFrame,1,floorMask).geometry;
  const g=withPosts(trace,snapped,originalMask,originalFrame);
  const parts=trace.parts(g),quads=build(parts);
  const excluded=original===sprite?floorMask:trace.terrain?parcelMask(tiles,frame,trace.climate):null;
  if(trace.scaffold)quads.push(...build(scaffoldParts(trace.scaffold,measure(raw,excluded),maskOf(quads,frame),frame,parts)));
  const projected=maskOf(quads,frame);
  // Compare closed outlines symmetrically when the new scaffold has real,
  // enclosed gaps. The independent open projection remains in the manifest.
  const shape=trace.scaffold&&!ground?closedMask(projected,frame.width,frame.height):projected;
  const fit=quads.length?iou(measure(want,excluded),measure(shape,excluded)):null;
  const parcelFit=excluded?iou(want,shape.map((v,i)=>v||excluded[i])):null;
  const skins=new Map();
  const roofDonors=trace.roofTextureDonors??[];
  const roofDonorNames=new Set(roofDonors.map(([,source])=>source));
  const roofSkins=new Map();
  const occlusionDonors=new Map(trace.potTextureDonor?[trace.potTextureDonor]:roofDonors);
  const roof=trace.rearRoofSwatch;
  const paving=trace.terracePaving;
  const roofSwatch=trace.borrowedRoofSwatch;
  const roofSources=roofSwatch?.map(([x,y])=>sprite.owner(x,y).sprite.id)??[];
  function cleanBorrowedRoof(texture){
    const copy={...texture,rgba:Buffer.from(texture.rgba)};
    fillSourceSwatch(copy,sprite,roofSwatch,(rgba,at)=>{
      const [r,g,b,a]=rgba.subarray(at,at+4);
      return !a||(r>g+18&&r>b+25);
    });
    return copy;
  }
  for(const q of quads){
    q.seen=authentic(q.normal);q.sprite=sprite;
    if(trace.wallCells){q.wallCells=true;q.uvDensity=trace.uvDensity;}
    if(trace.mirroredRoofSlopes?.includes(q.kind)||trace.surfaceDonors?.[q.kind]||trace.mirroredDonors?.[q.kind])q.seen=false;
    if(!q.seen)continue;
    q.samplePixelCells=trace.samplePixelCells;
    q.uvDensity=trace.uvDensity;
    const t=skinVisible(q,quads,sprite,frame,ground?null:want);
    if(trace.icePixels&&q.part==='igloo'){
      // Ice belongs to the ground plane. Fill leaks at the curved edge
      // using the remaining snow on the same dome panel.
      const ice=trace.icePixels;
      for(let i=0;i<t.rgba.length;i+=4)if(ice.some(c=>c.every((v,k)=>v===t.rgba[i+k])))t.rgba[i+3]=0;
    }
    if(trace.handleSwatch&&q.part==='handle')fillSourceSwatch(t,sprite,trace.handleSwatch,(rgba,at)=>{
      const [r,g,b,a]=rgba.subarray(at,at+4);
      return a&&g>Math.max(r,b)+10;
    });
    q.coverage_from_drawing=+t.coverage.toFixed(3);
    q.hidden_by_solid=+t.hidden.toFixed(3);
    q.openings=+t.openings.toFixed(3);
    const surfaceFill=trace.surfaceFill?.[q.kind];
    if(surfaceFill)fillSourceSwatch(t,sprite,surfaceFill,(rgba,at)=>!rgba[at+3]&&!t.open[at/4]);
    if(trace.extendBlueRoof?.includes(q.kind))extendBlueRoof(t);
    if([roof?.fill].flat().includes(q.kind)){
      fillSourceSwatch(t,sprite,roof.pixels,(rgba,at)=>{
        if(t.open[at/4])return false;
        const [r,g,b,a]=rgba.subarray(at,at+4);
        return !a||(roof.accepts&&!roof.accepts(r,g,b));
      });
    }
    if(paving&&q.kind==='terrace-top'){
      fillSourceSwatch(t,sprite,paving.pixels,(rgba,at)=>{
        const [r,g,b,a]=rgba.subarray(at,at+4),minimum=Math.min(r,g,b);
        return !a||minimum<paving.minimum||Math.max(r,g,b)-minimum>16;
      });
      q.borrow_mode='terrace-paving';
    }
    if(t.coverage||t.openings){
      // Fill the rear donor from actual roofing before nearest-texel padding
      // stretches any exposed edge into the areas hidden in the source view.
      if(roofSwatch&&roofDonorNames.has(q.kind))roofSkins.set(q.kind,cleanBorrowedRoof(t));
      skins.set(q.kind,occlusionDonors.has(q.kind)?t:fillTexture(t));
    }
    if(t.source_sprites)q.source_sprites=t.source_sprites;
  }
  for(const [occludedFace,donorFace] of occlusionDonors){
    if(!skins.has(occludedFace))continue;
    const target=quads.find(q=>q.kind===occludedFace),donor=quads.find(q=>q.kind===donorFace);
    const opposite=roofDonors.length>0;
    const donorTexture=roofSkins.get(donorFace)??skins.get(donorFace);
    fillFromDonor(skins.get(occludedFace),donorTexture,opposite);
    target.borrowed_surfaces=[donorFace];
    target.borrow_mode=opposite?'opposite-slope-fill':'adjacent-pot-fill';
    if(sprite.layers)target.source_sprites=[...new Set([...target.source_sprites,...donor.source_sprites,...roofSources])];
  }
  const handlePalette=new Set();
  if(trace.handleSwatch)for(let i=0;i<sprite.rgba.length;i+=4){
    const [r,g,b,a]=sprite.rgba.subarray(i,i+4);
    if(a===255&&b>g+17&&b>r*1.3)handlePalette.add(sprite.rgba.readUInt32BE(i));
  }
  for(const q of quads){
    if(q.seen&&skins.has(q.kind)){q.texture=skins.get(q.kind);q.borrowed_from=null;continue;}
    const roofDonor=roof?.source??q.opposite;
    if(roof?.face===q.kind&&skins.has(roofDonor)){
      const {width,height}=skins.get(roofDonor);
      q.texture={width,height,rgba:Buffer.alloc(width*height*4)};
      fillSourceSwatch(q.texture,sprite,roof.pixels);
      q.borrowed_from=roofDonor;q.borrowed_surfaces=[roofDonor];q.borrow_mode='repeated-roof-swatch';
      continue;
    }
    const tile=trace.rearFacadeTile;
    const tileSkin=tile&&skins.get(tile.source);
    if(tileSkin&&tile.parts.includes(q.part)&&/-[xz]0$/.test(q.kind)){
      const [left,top,bayWidth,floorHeight]=tile.rect,[a,b,c]=q.corners;
      const fullHeight=floorHeight===undefined;
      const span=Math.hypot(b[0]-a[0],b[2]-a[2]);
      let density=2;
      if(fullHeight){
        const [from,to]=quads.find(face=>face.kind===tile.source).corners;
        density=tileSkin.width/Math.hypot(to[0]-from[0],to[2]-from[2]);
      }
      const width=Math.max(1,Math.round(density*span));
      const height=fullHeight?tileSkin.height:Math.max(1,Math.round(Math.abs(c[1]-b[1])));
      const repeats=Math.max(1,Math.round(width/bayWidth));
      const rgba=Buffer.alloc(width*height*4);
      for(let y=0;y<height;y++)for(let x=0;x<width;x++){
        const sx=fullHeight?Math.floor((x+.5)*repeats*bayWidth/width)%bayWidth:x%bayWidth;
        const sy=fullHeight?y:top+y%floorHeight;
        const src=(sy*tileSkin.width+left+sx)*4;
        tileSkin.rgba.copy(rgba,(y*width+x)*4,src,src+4);
      }
      q.texture={width,height,rgba};q.borrowed_from=tile.source;
      q.borrowed_surfaces=[tile.source];q.borrow_mode=fullHeight?'full-height-facade-bay':'repeated-window-bay';continue;
    }
    const mirrored=trace.mirroredDonors?.[q.kind];
    const mirrorNames=mirrored?[mirrored].flat():[];
    const registeredDonor=trace.registeredFacadeDonors?.[q.kind];
    const facadeDonor=trace.surfaceDonors?.[q.kind]??trace.facadeDonors?.[q.kind]??registeredDonor;
    const donorTexture=skins.get(facadeDonor);
    let borrowed;
    if(mirrorNames.length&&mirrorNames.every(name=>skins.has(name))){
      const donors=mirrorNames.map(name=>({face:quads.find(f=>f.kind===name),texture:roofSkins.get(name)??skins.get(name)}));
      borrowed={texture:mirroredSurface(q,donors,trace.fullWidthMirror===q.kind),sources:mirrorNames,mode:'mirrored-surface'};
    }else if(donorTexture){
      const aligned=registeredDonor===facadeDonor;
      const texture=aligned?registerFacade(q,quads.find(f=>f.kind===facadeDonor),donorTexture):donorTexture;
      borrowed={texture,sources:[facadeDonor],mode:aligned?'registered-facade':'adjacent-facade'};
    }else borrowed=borrowSkin(q,quads,skins);
    if(!borrowed.sources.length&&(q.seen||Math.abs(q.normal[1])<1e-6)){
      const painted=quads.filter(f=>f.part===q.part&&f.coverage_from_drawing>0);
      const donor=painted.find(f=>f.normal.every((n,k)=>Math.abs(n-q.normal[k])<1e-6))??painted[0];
      if(donor){q.texture=skins.get(donor.kind);q.borrowed_from=donor.kind;q.borrowed_surfaces=[donor.kind];q.borrow_mode='adjacent-surface';continue;}
    }
    if(q.scaffoldPixel&&!borrowed.sources.length){
      const [x,y]=q.scaffoldPixel,offset=(y*sprite.width+x)*4;
      const donor='scaffold-'+x+'-'+y;
      q.texture={width:1,height:1,rgba:sprite.rgba.subarray(offset,offset+4)};
      q.borrowed_from=donor;q.borrowed_surfaces=[donor];q.borrow_mode='brace-source-pixel';
      if(sprite.layers)q.source_sprites=[sprite.owner(x,y).sprite.id];
      continue;
    }
    const material=trace.materialSwatch;
    if(material&&q.part.startsWith(material.part)&&!borrowed.sources.length){
      q.texture={width:8,height:8,rgba:Buffer.alloc(8*8*4)};
      fillSourceSwatch(q.texture,sprite,material.pixels);
      q.borrowed_from='source-material';
      q.borrowed_surfaces=[];
      q.borrow_mode='material-swatch';
      continue;
    }
    q.texture=borrowed.texture;
    q.borrowed_from=borrowed.sources.join(', ')||null;
    q.borrowed_surfaces=borrowed.sources;q.borrow_mode=borrowed.mode;
    if(trace.handleSwatch&&q.part==='handle'&&!q.seen&&q.borrowed_from){
      // A mirrored inner face can include green from the overlapping lid.
      q.texture={...q.texture,rgba:Buffer.from(q.texture.rgba)};
      fillSourceSwatch(q.texture,sprite,trace.handleSwatch,(rgba,at)=>rgba[at+3]&&!handlePalette.has(rgba.readUInt32BE(at)));
      q.borrow_mode='opposite-face-with-blue-handle-swatch';
    }
    if(trace.rearPlasterSwatch&&q.part==='walls-house'&&!q.seen&&q.borrowed_from){
      // The separate yellow entry block must not be copied onto a rear wall.
      q.texture={...q.texture,rgba:Buffer.from(q.texture.rgba)};
      fillSourceSwatch(q.texture,sprite,trace.rearPlasterSwatch,(rgba,at)=>{
        const [r,g,b,a]=rgba.subarray(at,at+4);
        return a&&r>130&&r>b+50&&g>b+20;
      });
      q.borrow_mode='opposite-facade-with-plaster-swatch';
    }
  }
  if(trace.rearFacadeContinuation)continueRearFacade(quads,trace.rearFacadeContinuation);
  if(trace.rearSeam)joinRearSeam(quads,sprite,trace.rearSeam);
  if(trace.rearSnowSwatch)for(const q of quads.filter(q=>q.part==='igloo'&&!q.seen)){
    // The opposite dome panel can include the shadow cast by the entrance.
    q.texture={...q.texture,rgba:Buffer.from(q.texture.rgba)};
    fillSourceSwatch(q.texture,sprite,trace.rearSnowSwatch,(rgba,at)=>{
      const [r,g,b,a]=rgba.subarray(at,at+4);
      return a&&Math.max(r,g,b)<=100;
    });
  }
  if(sprite.layers)for(const q of quads.filter(q=>q.borrowed_from&&q.borrow_mode!=='brace-source-pixel')){
    const donors=q.borrowed_surfaces??[q.borrowed_from];
    q.source_sprites=[...new Set(quads.filter(f=>donors.includes(f.kind)).flatMap(f=>f.source_sprites??[]))];
  }
  if(roofSwatch)for(const q of quads.filter(q=>!q.seen&&q.borrowed_from&&q.kind.includes('-roof-'))){
    q.texture=cleanBorrowedRoof(q.texture);
    q.source_sprites=[...new Set([...q.source_sprites,...roofSources])];
  }
  const r=v=>+v.toFixed(3);
  const summary={sprite:sprite.id,sprite_offset:sprite.meta.offset,silhouette:ground?'raw':'closed',openings:r(openings),
    ...(trace.terrain?{silhouette_excludes_ground:true,silhouette_iou_with_ground:r(parcelFit)}:{}),
    ...(trace.scaffold?{scaffold_beams:quads.filter(q=>q.pixelAligned).length/6,scaffold_braces:quads.filter(q=>q.scaffoldBrace).length/6,
      silhouette_iou_open_scaffold:r(iou(measure(raw,excluded),measure(projected,excluded)))}:{}),
    geometry:Object.fromEntries(Object.entries(g).filter(([,v])=>typeof v==='number').map(([k,v])=>[k,r(v)])),
    silhouette_iou_read:fit===null?null:r(iou(measure(want,excluded),measure(maskOf(build(trace.parts(read)),frame),excluded))),
    silhouette_iou_snapped:fit===null?null:r(fit),
    faces:quads.length,faces_from_drawing:quads.filter(q=>q.seen).length,faces_borrowed:quads.filter(q=>!q.seen).length,
    posts:g.posts??[],triangles:quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0)};
  return {trace,sprite,original,frame,geometry:g,quads,fit,fit_read:summary.silhouette_iou_read,summary};
}
/** The tile's ground as one quad, its pixels de-sheared from the ground sprite's diamond. */
function tileQuad(x,z){
  return {kind:'ground',part:'ground',corners:[[x,0,z],[x+16,0,z],[x+16,0,z+16],[x,0,z+16]],normal:[0,1,0],seen:true,borrowed_from:null};
}
function groundQuad(spriteId,climate,tile,solid,load=loadSprite){
  const sprite=load(spriteId,climate);
  const frame={left:sprite.meta.offset[0],top:sprite.meta.offset[1],width:sprite.width,height:sprite.height};
  const q=tileQuad(0,0);
  q.texture=mend(skin(q,sprite,frame));
  q.sprite=sprite;
  q.corners=tileQuad(tile.x,tile.z).corners;
  q.source_shift=[2*(tile.x-tile.z),tile.x+tile.z];
  if(solid?.trace.terrain){
    q.samplePixelCells=solid.trace.groundPixelCells;
    q.uvDensity=solid.trace.groundPixelCells?4:undefined;
    const t=skinVisible(q,solid.quads,solid.sprite,solid.frame);
    if(t.coverage){
      const {groundPaving,groundGrass}=solid.trace;
      if(groundPaving||groundGrass){
        const donor=solid.sprite.layers?.[0].sprite??solid.sprite;
        fillSourceSwatch(t,donor,groundPaving??groundGrass,groundGrass?(rgba,at)=>{
          const [r,g,b,a]=rgba.subarray(at,at+4);
          return !a||Math.min(r,g,b)>=136||r>125&&r>g*1.48||Math.max(r,g,b)<29;
        }:undefined);
        t.source_sprites=[...new Set([...(t.source_sprites??[]),donor.id])];
      }
      q.texture=fillTexture(t);q.sprite=solid.sprite;q.source_shift=[0,0];
      q.source_sprites=t.source_sprites;
    }
  }
  return q;
}

function extendGround(ground,leftEdge,rearEdge){
  // Keep the floor and terrain distinct in the depth buffer at their join.
  ground.groundOffset=-.00002;
  const [a,b,,d]=ground.corners,[x,y,z]=a;
  const {width,height,rgba}=ground.texture;
  const faces=[ground];
  // Continue the edge texels over the narrow strip without rescaling the tile.
  function add(corners,sourceCorners,texture){
    faces.push({...ground,corners,sourceCorners,texture,
      borrowed_from:'ground',borrowed_surfaces:['ground'],borrow_mode:'ground-edge'});
  }
  if(rearEdge<z)add([[x,y,rearEdge],[b[0],y,rearEdge],b,a],[a,b,b,a],
    {width,height:1,rgba:rgba.subarray(0,width*4)});
  if(leftEdge<x){
    const column=Buffer.alloc(height*4);
    for(let v=0;v<height;v++)rgba.copy(column,v*4,v*width*4,v*width*4+4);
    add([[leftEdge,y,z],a,d,[leftEdge,y,d[2]]],[a,a,d,d],{width:1,height,rgba:column});
    if(rearEdge<z)add([[leftEdge,y,rearEdge],[x,y,rearEdge],a,[leftEdge,y,z]],
      [a,a,a,a],{width:1,height:1,rgba:rgba.subarray(0,4)});
  }
  return faces;
}

/** Pack face textures with a replicated border and cap redundant upscaling. */
function packAtlas(faces){
  const tiles=faces.map(face=>({face,w:face.texture.width+2*PAD,h:face.texture.height+2*PAD})).sort((a,b)=>b.h-a.h);
  const lineWidth=Math.max(...tiles.map(t=>t.w),Math.ceil(Math.sqrt(tiles.reduce((area,t)=>area+t.w*t.h,0))));
  let x=0,y=0,lineHeight=0,right=0;
  for(const tile of tiles){
    if(x+tile.w>lineWidth){x=0;y+=lineHeight;lineHeight=0;}
    tile.x=x;tile.y=y;
    x+=tile.w;right=Math.max(right,x);lineHeight=Math.max(lineHeight,tile.h);
  }
  const scale=right*(y+lineHeight)*S*S>8*1024*1024?S/2:S;
  const width=right*scale,height=(y+lineHeight)*scale;
  const rgba=Buffer.alloc(width*height*4);
  for(const {face:f,x:cx,y:cy} of tiles){
    const t=f.texture;
    for(let y=-PAD;y<t.height+PAD;y++)for(let x=-PAD;x<t.width+PAD;x++){
      const sx=Math.max(0,Math.min(t.width-1,x)),sy=Math.max(0,Math.min(t.height-1,y));
      const src=(sy*t.width+sx)*4;
      for(let dy=0;dy<scale;dy++)for(let dx=0;dx<scale;dx++){
        const px=(cx+PAD+x)*scale+dx,py=(cy+PAD+y)*scale+dy;
        t.rgba.copy(rgba,(py*width+px)*4,src,src+4);
      }
    }
    f.atlas_rect=[(cx+PAD)*scale,(cy+PAD)*scale,t.width*scale,t.height*scale];
  }
  return {width,height,rgba,scale};
}

/** One model file: the chosen faces as a mesh in tile units. */
function mesh(faces,atlas,spriteId){
  const part={positions:[],normals:[],colours:[],uv0:[],indices:[],source_pixels:[]};
  for(const f of faces){
    const c=f.corners,n=c.length,base=part.positions.length;
    // uv of skin(): u along a->b, v along b->c; a triangle's apex is (1,1).
    const uv=n===4?[[0,0],[1,0],[1,1],[0,1]]:[[0,0],[1,0],[1,1]];
    const P=c.map(([x,y,z])=>[x/16,y/32+(f.kind==='ground'?(f.groundOffset??-.012):0),z/16]);
    const e1=[0,1,2].map(k=>P[1][k]-P[0][k]),e2=[0,1,2].map(k=>P[2][k]-P[0][k]);
    let normal=[e1[1]*e2[2]-e1[2]*e2[1],e1[2]*e2[0]-e1[0]*e2[2],e1[0]*e2[1]-e1[1]*e2[0]];
    const l=Math.hypot(...normal)||1;normal=normal.map(v=>v/l);
    const sprite=f.sprite??null;
    for(let i=0;i<n;i++){
      part.positions.push(P[i].map(v=>+v.toFixed(5)));
      part.normals.push(normal.map(v=>+v.toFixed(4)));
      part.colours.push([1,1,1,1]);
      const [u,v]=f.textureUV?.[i]??uv[i];
      part.uv0.push([(f.atlas_rect[0]+u*f.atlas_rect[2])/atlas.width,(f.atlas_rect[1]+v*f.atlas_rect[3])/atlas.height]);
      const projected=project(f.sourceCorners?.[i]??c[i]),[sx,sy]=projected.map((v,k)=>v-(f.source_shift?.[k]??0));
      const px=Math.round(sx-(sprite?.meta.offset[0]??0)),py=Math.round(sy-(sprite?.meta.offset[1]??0));
      const owner=sprite?.owner?.(px,py);
      const id=owner?.sprite.id??sprite?.id??spriteId;
      part.source_pixels.push(owner?[id,Math.round(sx-owner.dx-owner.sprite.meta.offset[0]),Math.round(sy-owner.dy-owner.sprite.meta.offset[1])]
        :sprite&&!sprite.layers?[id,px,py]:[id,-1,-1]);
    }
    part.indices.push(base,base+1,base+2);if(n===4)part.indices.push(base,base+2,base+3);
  }
  return part;
}

function bounds(faces){
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(const f of faces)for(const c of f.corners)for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],c[k]);hi[k]=Math.max(hi[k],c[k]);}
  return [[lo[0]/16,lo[1]/32,lo[2]/16],[hi[0]/16,hi[1]/32,hi[2]/16]];
}

function sourcePalette(sources){
  const palette=new Map();
  for(const {id,width,height,rgba,owner,meta} of sources){
    for(let i=0;i<width*height;i++)if(rgba[i*4+3]===255){
      const x=i%width,y=Math.floor(i/width),layer=owner?.(x,y);
      const pixel=layer?[layer.sprite.id,x+meta.offset[0]-layer.dx-layer.sprite.meta.offset[0],
        y+meta.offset[1]-layer.dy-layer.sprite.meta.offset[1]]:[id,x,y];
      palette.set(rgba.readUInt32BE(i*4),pixel);
    }
  }
  return palette;
}

const companyBlue=(r,g,b)=>b>r*1.35&&b>g*1.2;

// Some de-occluded regions use interpolated neighbours. Snap those texels to
// colours from the same source drawing and retain a source index for the UVs.
function retainSourceColours(rgba,palette){
  const nearest=new Map();
  for(let i=0;i<rgba.length;i+=4){
    const colour=rgba.readUInt32BE(i);
    if(palette.has(colour))continue;
    if(!nearest.has(colour)){
      let chosen,minimum=Infinity;
      for(const pixel of palette.keys()){
        const d=(rgba[i]-(pixel>>>24))**2+(rgba[i+1]-((pixel>>>16)&255))**2+(rgba[i+2]-((pixel>>>8)&255))**2;
        if(d<minimum){minimum=d;chosen=pixel;}
      }
      nearest.set(colour,chosen);
    }
    rgba.writeUInt32BE(nearest.get(colour),i);
  }
}

function sourcedPart(name,faces,atlas,palette,id){
  const part={...mesh(faces,atlas,id),name};
  if(name==='ground'){
    part.normals=part.positions.map(()=>[0,1,0]);
    part.indices=[0,2,1,0,3,2];
  }
  let vertex=0;
  part.source_pixels=faces.flatMap(face=>face.corners.map(()=>{
    const [u,v]=part.uv0[vertex++];
    const offset=(Math.floor(v*atlas.height)*atlas.width+Math.floor(u*atlas.width))*4;
    const p=(face.palette??palette).get(atlas.rgba.readUInt32BE(offset));
    if(!p)throw Error('Atlas texel missing from source sprite on '+name);
    return p;
  }));
  return part;
}

function alignTextureEdge(texture,{end,colours},palette){
  for(const colour of colours)if(!palette.has(colour))throw Error('Texture edge uses a colour absent from the source sprite');
  const {width,height}=texture,rgba=Buffer.from(texture.rgba);
  const rows=Math.min(2,height),start=end?height-rows:0;
  for(let y=start;y<start+rows;y++)for(let x=0;x<width;x++){
    rgba.writeUInt32BE(colours[Math.floor(x/2)%colours.length],(y*width+x)*4);
  }
  return {...texture,rgba};
}

function alignHorizontalBand(texture,{lower,upper,colour,isBand,fallback},palette){
  if(!palette.has(colour)||!palette.has(fallback))throw Error('Texture band uses a colour absent from the source sprite');
  const {width,height,rgba:source}=texture,rgba=Buffer.from(source);
  const first=Math.round(height*lower),last=Math.max(first+1,Math.round(height*upper));
  for(let x=0;x<width;x++){
    const offset=y=>(y*width+x)*4;
    let below=first-1,above=last;
    while(below>=0&&isBand(source,offset(below)))below--;
    while(above<height&&isBand(source,offset(above)))above++;
    const bottomColour=below>=0?source.readUInt32BE(offset(below)):fallback;
    const topColour=above<height?source.readUInt32BE(offset(above)):fallback;
    for(let y=0;y<height;y++){
      const at=offset(y);
      if(y>=first&&y<last)rgba.writeUInt32BE(colour,at);
      else if(isBand(source,at))rgba.writeUInt32BE(y<first?bottomColour:topColour,at);
    }
  }
  return {...texture,rgba};
}

function texturedMapLayer(trace,load,palette,composite){
  const layer=texturedSolid({read:()=>({}),holes:'ground',...trace},undefined,load,composite);
  const {quads}=layer;
  const surfaceGroup=q=>q.kind.split(/-(band-\d+)-/)[1]??'';
  const [x,z]=trace.anchor??[0,0];
  const filled=new Set();
  for(const q of quads){
    if(trace.keep&&!trace.keep(q))continue; // another view paints this face
    const fixed=trace.faceSwatch?.(q);
    const swatch=trace.surfaceSwatches?.[q.kind]??trace.surfaceSwatches?.[q.part];
    if(swatch&&!fixed&&(swatch.replace||!q.coverage_from_drawing)){
      if(swatch.replace)q.texture={...q.texture,rgba:Buffer.from(q.texture.rgba)};
      else{
        const width=Math.max(8,q.texture.width),height=Math.max(8,q.texture.height);
        q.texture={width,height,rgba:Buffer.alloc(width*height*4)};
      }
      fillSourceSwatch(q.texture,trace.layers?composite:load(trace.sprite),swatch.pixels,swatch.replace);
    }else if(fixed||!q.coverage_from_drawing&&!q.borrowed_from){
      const painted=fixed?[]:quads.filter(f=>f.part===q.part&&f.coverage_from_drawing>0);
      const donor=painted.find(f=>surfaceGroup(f)===surfaceGroup(q))??painted[0];
      if(donor)q.texture=donor.texture;
      else if(fixed||trace.swatches?.[q.part]){
        const [id,sx,sy]=fixed??trace.swatches[q.part],source=load(id),start=(sy*source.width+sx)*4;
        const rgba=source.rgba.subarray(start,start+4);
        if(rgba[3]!==255)throw Error('Non-opaque source material for '+q.part);
        q.texture={width:1,height:1,rgba:Buffer.from(rgba)};
      }else throw Error('Missing source material for '+q.part);
    }
    const edge=trace.edgeSwatches?.[q.kind];
    if(edge)q.texture=alignTextureEdge(q.texture,edge,palette);
    const band=trace.horizontalBands?.[q.kind];
    if(band)q.texture=alignHorizontalBand(q.texture,band,palette);
    if(!filled.has(q.texture.rgba)){
      retainSourceColours(q.texture.rgba,palette);
      filled.add(q.texture.rgba);
    }
    q.sourceCorners=q.corners;
    q.corners=q.corners.map(([a,b,c])=>[a+x,b,c+z]);
    q.palette=palette;
  }
  trace.refineSurfaceTextures?.(quads,load(trace.sprite));
  return layer;
}

function nativeSpriteLayers(load,layers){
  const placed=layers.map(([id,x,z,y=0])=>({sprite:load(id),dx:2*(x-z),dy:x+z-y})),[{sprite,dx,dy}]=placed;
  // joinSprites hands a lone sprite back where it was; it still has to move.
  if(placed.length===1&&(dx||dy))return {...sprite,meta:{...sprite.meta,offset:[sprite.meta.offset[0]+dx,sprite.meta.offset[1]+dy]}};
  return joinSprites(placed);
}

function maskSprite(sprite,accept){
  if(!accept)return sprite;
  const {width,height}=sprite,rgba=Buffer.from(sprite.rgba);
  for(let y=0;y<height;y++)for(let x=0;x<width;x++)if(!accept(x,y,sprite))rgba[(y*width+x)*4+3]=0;
  return {...sprite,rgba};
}

/** Use one side of a square marking for every side, with the tile centre fixed. */
function centreSquareMarking(texture){
  const {width:n,rgba}=texture,source=Buffer.from(rgba);
  for(let y=0;y<n;y++)for(let x=0;x<n;x++){
    let sx=x,sy=y;
    for(let i=0;i<3&&!(sy<=sx&&sy<n-1-sx);i++)[sx,sy]=[sy,n-1-sx];
    const start=(sy*n+sx)*4;
    source.copy(rgba,(y*n+x)*4,start,start+4);
  }
}

export function traceMapObject(trace,load,textureFile){
  const tiles=trace.tiles??(trace.ground?[{x:0,z:0,ground:trace.ground}]:[]);
  const compound=Boolean(trace.tiles),components=trace.components;
  const solid=compound||Boolean(trace.sprite)||Boolean(components?.length);
  const composite=compound?joinSprites(tiles.flatMap(({x,z,ground,sprite})=>[ground,sprite].filter(Boolean)
    .map(id=>({sprite:load(id),dx:2*(x-z),dy:x+z})))):null;
  const groundDrawing=compound?maskSprite(composite,trace.groundMask):null;
  const objectSources=compound?[...new Set(tiles.flatMap(t=>[t.ground,t.sprite]).filter(Boolean))].map(id=>load(id)):
    // paletteSprites: extra sprites whose pixels faceSwatch may place (e.g. sparks).
    trace.sprite?[load(trace.sprite),...(trace.paletteSprites??[]).map(id=>load(id))]:[];
  const objectPalette=sourcePalette(objectSources);
  const parcelPalette=compound?new Map([...(trace.groundMask?sourcePalette([groundDrawing]):objectPalette)].filter(([colour])=>
    !companyBlue(colour>>>24,(colour>>>16)&255,(colour>>>8)&255))):null;
  const {quads,summary,frame}=!components&&solid?texturedMapLayer(trace,load,objectPalette,composite):{quads:[],summary:null};
  const measured=components?.map((component,i)=>{
    const sources=component.layers?.map(([id])=>load(id))??[load(component.sprite)];
    const drawing=maskSprite(component.layers?nativeSpriteLayers(load,component.layers):sources[0],component.mask);
    const layer=texturedMapLayer(component,load,sourcePalette(component.mask?[drawing]:sources),drawing);
    for(const q of layer.quads){
      // A vehicle is drawn from eight sides: each view keeps the faces it sees best and turns them back.
      if(component.keep&&!component.keep(q))continue;
      if(component.place)q.corners=q.corners.map(component.place);
      q.part=component.place?q.part:`${i+1}-${q.part}`;
      quads.push(q);
    }
    return {...layer.summary,anchor:component.anchor,...(component.layers?{layers:component.layers}:{})};
  });
  const overlays=trace.groundOverlays??[];
  const groundPalettes=tiles.map(t=>sourcePalette([load(t.ground)]));
  const grounds=tiles.map((tile,i)=>{
    const q=groundQuad(tile.ground,0,tile,null,load);
    q.groundOffset=solid?-.00002:0;
    if(compound||!solid||trace.preciseGround||overlays.length||trace.groundMask){
      const source=compound?groundDrawing:maskSprite(nativeSpriteLayers(load,[[tile.ground,0,0,0],...overlays]),trace.groundMask);
      const sourceFrame=compound?frame:{left:source.meta.offset[0],top:source.meta.offset[1],width:source.width,height:source.height};
      const skin=skinVisible({...q,samplePixelCells:true,uvDensity:compound?3:8},compound?quads:[],source,sourceFrame);
      if(skin.coverage){
        if(compound){
          // A column of the blue building can spill past its traced edge into
          // the courtyard. Keep the company colour on the raised geometry.
          for(let offset=0;offset<skin.rgba.length;offset+=4){
            const [r,g,b]=skin.rgba.subarray(offset,offset+3);
            if(companyBlue(r,g,b))skin.rgba[offset+3]=0;
          }
        }
        if(trace.groundSwatch)fillSourceSwatch(skin,source,trace.groundSwatch);
        q.texture=fillTexture(skin);
        if(trace.centredGroundMarking)centreSquareMarking(q.texture);
        if(compound)groundPalettes[i]=parcelPalette;
        else if(trace.groundMask)groundPalettes[i]=sourcePalette([source]);
        else if(overlays.length)groundPalettes[i]=sourcePalette([tile.ground,...overlays.map(([id])=>id)].map(id=>load(id)));
      }
    }
    retainSourceColours(q.texture.rgba,groundPalettes[i]);
    return q;
  });
  const atlas=packAtlas([...quads,...grounds]);
  const groups=Object.groupBy(quads,q=>q.part);
  const parts=[...Object.entries(groups).map(([name,faces])=>sourcedPart(name,faces,atlas,objectPalette,trace.sprite)),
    ...grounds.map((face,i)=>sourcedPart('ground',[face],atlas,groundPalettes[i],tiles[i].ground))];
  let measurements=components?{components:measured,ground_overlays:overlays}:summary;
  if(compound){
    const raw=Uint8Array.from({length:frame.width*frame.height},(_,i)=>composite.rgba[i*4+3]>=250?1:0);
    measurements={source_sprites:objectSources.map(s=>s.id),triangles:summary.triangles,
      composed_silhouette_iou:+iou(raw,maskOf([...quads,...grounds],frame)).toFixed(3)};
  }
  return {model:{parts,trace:measurements,style:'traced-from-sprite',texture_file:textureFile,
    preview_bounds:bounds([...quads,...grounds]),preview_elevation:Math.PI/6,unlit:true,proposal:true},atlas};
}

// Register individual material faces to the drawing. A foreground detail
// (e.g. a chimney) must never be baked into the surface behind it.
function registerDrawing(faces,source,{left,top,centre,radial,endWall}){
  const {width,height,rgba}=source,palette=sourcePalette([source]);
  const panels=faces.filter(f=>f.sprite===source);
  const rows=Array.from({length:height},()=>[]);
  for(const face of panels){
    // Match the five-decimal tile coordinates written by mesh() on shared edges.
    const corners=face.corners.map(p=>p.map((v,k)=>{
      const scale=k===1?32:16;
      return +(v/scale).toFixed(5)*scale;
    }));
    const ys=corners.map(p=>project(p)[1]-top),panel={face,corners};
    for(let y=Math.max(0,Math.floor(Math.min(...ys)));y<Math.min(height,Math.max(...ys));y++)rows[y].push(panel);
  }
  const owners=Array.from({length:width*height},(_,i)=>{
    if(!rgba[i*4+3])return;
    const y=Math.floor(i/width);
    return surfaceAt([left+i%width+.5,top+y+.5],rows[y])?.quad.face;
  });
  const visible=new Set(owners);
  for(const face of panels){
    const [nx,ny,nz]=face.normal;
    const reverse=!visible.has(face);
    if(reverse&&!radial&&(nx+nz+ny>0||ny<-.9))continue;
    const [cx,cz]=centre(face.part);
    const band=radial?Number(face.kind.match(/-band-(\d+)-/)?.[1]):NaN;
    if(radial&&Number.isFinite(band)){
      face.texture=radial(face,band,source,owners);
      face.palette=palette;
      continue;
    }
    if(radial&&reverse)continue;
    const borrowEnd=reverse&&endWall&&face.kind.endsWith('-wall-z0');
    const points=face.corners.map(([x,y,z])=>project(!reverse?[x,y,z]:borrowEnd?endWall.map(x,y):
      [2*cx-x,y,2*cz-z]));
    const x0=Math.floor(Math.min(...points.map(p=>p[0]))),y0=Math.floor(Math.min(...points.map(p=>p[1])));
    const w=Math.ceil(Math.max(...points.map(p=>p[0])))-x0,h=Math.ceil(Math.max(...points.map(p=>p[1])))-y0;
    const pixels=Buffer.alloc(w*h*4);
    let painted=0;
    for(let y=0;y<h;y++)for(let x=0;x<w;x++){
      const u=x+x0-left,v=y+y0-top,i=v*width+u;
      if(u<0||u>=width||v<0||v>=height)continue;
      const owner=owners[i];
      if(!owner)continue;
      if(borrowEnd){
        if(!endWall.parts.includes(owner.part))continue;
      }else if(owner.part!==face.part||(!reverse&&owner!==face&&!face.scaffoldBrace))continue;
      pixels.writeUInt32BE(rgba.readUInt32BE(i*4),(y*w+x)*4);
      painted++;
    }
    if(!painted)continue;
    face.texture=fillTexture({width:w,height:h,rgba:pixels});
    retainSourceColours(pixels,palette);
    face.palette=palette;
    face.textureUV=points.map(([x,y])=>[(x-x0)/w,(y-y0)/h]);
  }
}

export function textureMaterialObject(trace,load,textureFile){
  const faces=build(trace.parts(load));
  const sources=new Map(trace.sources.map(id=>[id,load(id)]));
  const used=new Map();
  for(const face of faces){
    const {sprite,rect,strip}=trace.material(face.part,face.normal,face.kind);
    const source=sources.get(sprite),key=JSON.stringify([sprite,rect,strip?.pixels]);
    if(trace.drawing)face.sprite=source;
    if(!used.has(key)){
      const [x,y,width,height]=strip?[0,0,strip.pixels.length,1]:rect;
      if(width<1||height<1||(!strip&&(x<0||y<0||x+width>source.width||y+height>source.height)))
        throw Error('Source patch outside sprite '+sprite);
      const rgba=Buffer.alloc(width*height*4);
      if(strip){
        for(const [i,[sx,sy]] of strip.pixels.entries()){
          if(sx<0||sy<0||sx>=source.width||sy>=source.height)throw Error('Source strip outside sprite '+sprite);
          const offset=(sy*source.width+sx)*4;
          source.rgba.copy(rgba,i*4,offset,offset+4);
        }
      }else for(let row=0;row<height;row++){
        const from=((y+row)*source.width+x)*4;
        source.rgba.copy(rgba,row*width*4,from,from+width*4);
      }
      const patch={id:sprite,width,height,rgba},palette=sourcePalette([patch]);
      if(!palette.size)throw Error('Empty source patch '+sprite);
      for(const [colour,[id,px,py]] of palette){
        const [sx,sy]=strip?strip.pixels[px]:[x+px,y+py];
        palette.set(colour,[id,sx,sy]);
      }
      const texture=fillTexture(patch);
      retainSourceColours(texture.rgba,palette);
      used.set(key,{texture,palette});
    }
    Object.assign(face,used.get(key));
    if(strip){
      const [x,z]=strip.from,dx=strip.to[0]-x,dz=strip.to[1]-z;
      const spanSquared=dx*dx+dz*dz,width=strip.pixels.length;
      face.textureUV=face.corners.map(([px,,pz])=>{
        const u=Math.max(0,Math.min(1,((px-x)*dx+(pz-z)*dz)/spanSquared));
        return [(u*(width-1)+.5)/width,.5];
      });
    }
  }
  if(trace.drawing)registerDrawing(faces,sources.get(trace.drawing.sprite),trace.drawing);
  const grounds=(trace.materialGround??[]).map(([x,z,id])=>{
    const sprite=load(id),[left,top]=sprite.meta.offset;
    const frame={left,top,width:sprite.width,height:sprite.height};
    const tile={...tileQuad(0,0),samplePixelCells:true,uvDensity:8};
    const drawing=maskSprite(sprite,trace.terrainMask);
    const texture=fillTexture(skinVisible(tile,[],drawing,frame));
    const palette=sourcePalette([drawing]);
    retainSourceColours(texture.rgba,palette);
    return {...tileQuad(x,z),sprite,texture,palette,groundOffset:0};
  });
  const stripPages=new Map();
  const atlasFaces=faces.filter(face=>{
    if(!face.textureUV)return true;
    if(stripPages.has(face.texture))return false;
    stripPages.set(face.texture,face);
    return true;
  });
  const atlas=packAtlas([...atlasFaces,...grounds]);
  for(const face of faces)if(face.textureUV)face.atlas_rect=stripPages.get(face.texture).atlas_rect;
  const parts=Object.entries(Object.groupBy(faces,face=>face.part)).map(([name,faces])=>
    sourcedPart(name,faces,atlas));
  const surfaces=grounds.map(ground=>{
    if(!trace.terrainHeight)return [ground];
    const [x0,,z0]=ground.corners[0],faces=[];
    // Sample one shared heightfield while keeping the flat source tile UVs.
    for(let dz=0;dz<16;dz+=4)for(let dx=0;dx<16;dx+=4){
      const corners=[[dx,dz+4],[dx+4,dz+4],[dx+4,dz],[dx,dz]];
      for(const indices of [[0,1,2],[0,2,3]]){
        const points=indices.map(i=>corners[i]);
        faces.push({...ground,kind:'terrain',corners:points.map(([x,z])=>[x0+x,trace.terrainHeight(x0+x,z0+z),z0+z]),
          textureUV:points.map(([x,z])=>[x/16,z/16])});
      }
    }
    return faces;
  });
  for(const surface of surfaces)parts.push(sourcedPart(trace.terrainHeight?'terrain':'ground',surface,atlas));
  return {model:{parts,style:'authored-source-materials',texture_file:textureFile,
    preview_bounds:bounds([...faces,...surfaces.flat()]),preview_elevation:Math.PI/6,unlit:!!trace.drawing,proposal:true},atlas};
}

// Catalog x is OpenTTD y and catalog z is OpenTTD x: N=(0,0), E=(16,0), S=(16,16), W=(0,16).
const TILE_CORNERS={N:[0,0,8],E:[16,0,4],S:[16,16,2],W:[0,16,1]};
const OPPOSITE_CORNER={N:'S',S:'N',E:'W',W:'E'};

/** Corner heights and the two ground triangles of a native slope, as in GetPartialPixelZ. */
export function slopeTriangles(slope){
  const raised=slope&15,height={};
  for(const [name,[,,bit]] of Object.entries(TILE_CORNERS))height[name]=raised&bit?8:0;
  if(slope&16)height[OPPOSITE_CORNER[Object.keys(height).find(c=>!height[c])]]=16;
  const at=c=>{const [x,z]=TILE_CORNERS[c];return [x,height[c],z];};
  // The tile folds along W–E when N or S is the odd corner, otherwise along N–S.
  // Steep and two-adjacent-corner slopes are planar, so either fold is exact.
  const foldWE=!(slope&16)&&[8,2,13,7,10].includes(raised);
  const triangles=foldWE?[['N','W','E'],['S','E','W']]:[['W','S','N'],['E','N','S']];
  return {height,fold:foldWE?'W-E':'N-S',triangles:triangles.map(t=>t.map(at))};
}

/** A terrain tile with the native slope sprite mapped onto its two triangles. */
export function slopedGroundObject(trace,load,textureFile){
  const sprite=load(trace.ground);
  const frame={left:sprite.meta.offset[0],top:sprite.meta.offset[1],width:sprite.width,height:sprite.height};
  const palette=sourcePalette([sprite]);
  const {height,fold,triangles}=slopeTriangles(trace.groundSlope);
  const coverage=[];
  const faces=triangles.map((corners,i)=>{
    const face={kind:'ground',part:'field',corners,seen:true,borrowed_from:null,sprite,
      samplePixelCells:true,uvDensity:trace.uvDensity??8};
    const t=skinVisible(face,[],sprite,frame);
    // Only the u>=v half of the texture lies on the triangle; measure that half.
    let inside=0,painted=0;
    for(let y=0;y<t.height;y++)for(let x=0;x<t.width;x++)if((x+.5)/t.width>=(y+.5)/t.height){
      inside++;if(t.rgba[(y*t.width+x)*4+3])painted++;
    }
    coverage.push(+(painted/inside).toFixed(4));
    face.texture=fillTexture(t);
    retainSourceColours(face.texture.rgba,palette);
    face.groundOffset=0;
    return face;
  });
  const atlas=packAtlas(faces);
  const parts=[sourcedPart('field',faces,atlas,palette,trace.ground)];
  return {model:{parts,trace:{sprite:trace.ground,sprite_offset:sprite.meta.offset,slope:trace.groundSlope,
      corner_heights:height,fold,triangle_coverage:coverage,triangles:faces.length},
    style:'traced-from-sprite',texture_file:textureFile,preview_bounds:bounds(faces),
    preview_elevation:Math.PI/6,unlit:true,proposal:true},atlas};
}

export function exportHouse(rootId,output,appearance=0){
  const house=art.houses.find(h=>h.id===rootId);
  const id=`house-${rootId}`;
  const trace=appearance===0?TRACES[rootId]:ALTERNATE_HOUSE_TRACES[rootId]?.[appearance];
  if(!trace)throw Error(`Missing trace for ${id}, appearance ${appearance}`);
  fs.mkdirSync(output,{recursive:true});
  const tiles=trace.pairedSprite?art.houses.filter(h=>h.root===house.root).map(h=>({id:h.id,x:h.part[1]*16,z:h.part[0]*16})):[{id:rootId,x:0,z:0}];
  // A projected texel lies inside the sprite cell whose centre is at i + .5.
  const {sprite,original,geometry,quads,fit,fit_read,summary}=texturedSolid({...trace,samplePixelCells:true},tiles);
  // Native states straight from src/table/town_land.h: ground sprite, building
  // sprite. A state whose building sprite is not the traced one (construction
  // stages have their own drawings) is exported as its ground only and says so.
  const table=fs.readFileSync(path.join(root,'src/table/town_land.h'),'utf8');
  const drawRows=table.split('_town_draw_tile_data[] = {')[1].split('\n').filter(l=>l.trim().startsWith('M('));
  const entriesFor=id=>drawRows.slice(id*16,id*16+16).map(l=>l.slice(l.indexOf('(')+1,l.lastIndexOf(')')).split(',').map(v=>v.trim()));
  const entries=entriesFor(rootId),tileEntries=tiles.map(tile=>entriesFor(tile.id));
  const groundConstants={SPR_FLAT_BARE_LAND:3924,SPR_CONCRETE_GROUND:1420,SPR_FLAT_GRASS_TILE:3981,SPR_GRND_HOUSE_TOY1:4675,SPR_GRND_HOUSE_TOY2:4676};
  const number=v=>groundConstants[v]??Number(v);
  const first=appearance*4;
  const native=entries.slice(first,first+4).map((e,state)=>{
    const tileSprites=tileEntries.map((rows,i)=>({house:tiles[i].id,source_sprite:number(rows[first+state][2]),ground_sprite:number(rows[first+state][0])}));
    return {state,source_sprite:number(e[2]),ground_sprite:number(e[0]),palette:e[3],traced:tileSprites[0].source_sprite===trace.sprite,
      ...(tiles.length>1?{tile_sprites:tileSprites}:{})};
  });
  for(const n of native)if(!Number.isFinite(n.ground_sprite)||!Number.isFinite(n.source_sprite))throw new Error(`town_land.h entry unreadable for ${id} state ${n.state}`);
  // Construction states with their own drawing and a trace of it are their
  // own solids, read the same way; the others stay ground only.
  const states=new Map();
  for(const n of native){
    const source=n.tile_sprites?.[0].source_sprite??n.source_sprite;
    if(n.traced||states.has(source))continue;
    const st=STATE_TRACES[source];
    if(!st)continue;
    const solid=texturedSolid(trace.constructionSampling?{...st,...trace.constructionSampling}:st,tiles);
    for(const q of solid.quads)q.state_sprite=source;
    states.set(source,solid);
  }
  const sourceOf=n=>n.tile_sprites?.[0].source_sprite??n.source_sprite;
  for(const n of native){
    n.traced_state=states.get(sourceOf(n))?.summary??null;
    // Foundations (state 0) below the 0.95 bar are accepted as read: their
    // drawings mix walls, posts and flat dirt and are not one solid (user
    // decision, 8. 11. 2026, journal Node896). Frames and finished houses keep the bar.
    // Frames accepted below the bar one by one, by user decision with the reason.
    const ACCEPTED_FRAMES={1445:'ACCEPTED_BELOW_0.95_FRAME_2026-11-08'};   // bare rafters, four readings, journal Node899
    if(n.traced_state)n.traced_state.acceptance=n.traced_state.silhouette_iou_snapped===null?(states.get(sourceOf(n)).trace.terrain?'SOURCE_GROUND_ONLY':'SOURCE_EMPTY')
      :n.traced_state.silhouette_iou_snapped>=0.95?'MEETS_0.95':n.state===0&&trace.climate!==3?'ACCEPTED_BELOW_0.95_FOUNDATION_2026-11-08':ACCEPTED_FRAMES[sourceOf(n)]??'BELOW_0.95';
  }
  const grounds=new Map();
  const groundSources=new Map();
  const base=trace.groundContact?[quads,...[...states.values()].map(state=>state.quads)]
    .flatMap(faces=>faces.flatMap(face=>face.corners.filter(p=>p[1]===0))):[];
  const leftEdge=Math.min(0,...base.map(p=>p[0])),rearEdge=Math.min(0,...base.map(p=>p[2]));
  function groundsOf(n,solid){
    const ids=n.tile_sprites?.map(t=>t.ground_sprite)??[n.ground_sprite];
    return ids.flatMap((spr,i)=>{
      const key=[spr,i,solid?.trace.terrain?solid.sprite.id:0].join(':');
      if(!grounds.has(key)){
        const ground=groundQuad(spr,trace.climate??0,tiles[i],solid);
        grounds.set(key,trace.groundContact?extendGround(ground,leftEdge,rearEdge):[ground]);
        if(!groundSources.has(spr))groundSources.set(spr,loadSprite(spr,trace.climate??0));
      }
      return grounds.get(key);
    });
  }
  const finished={trace,sprite,quads,frame:{left:sprite.meta.offset[0],top:sprite.meta.offset[1],width:sprite.width,height:sprite.height}};
  const parts=new Set(quads.map(q=>q.part));
  const h=Math.max(...quads.flatMap(q=>q.corners.map(c=>c[1])));
  const preview={preview_bounds:[[0,0,0],[1+tiles.at(-1).x/16,+(Math.max(house.draws[first+3][4],h)/32).toFixed(4),1+tiles.at(-1).z/16]],preview_elevation:Math.PI/6,unlit:true,proposal:true,
    style:'traced-from-sprite',texture_file:'atlas.png'};
  // Parts in the order the trace declares them: the first is the ground mass,
  // the last the finishing one (roof or chimney); the middle phase shows all but it.
  const all=[...parts],order=all;
  const middle=order.length>1?order.slice(0,-1):order;
  // Phases 1 and 2 are the game's own construction states where those have a
  // traced drawing (foundations, bare frame); otherwise the finished solid's
  // parts in declaration order stand in for them.
  const stateOf=k=>{const n=native[k];return n&&!n.traced&&states.has(sourceOf(n))?sourceOf(n):null;};
  const stage0=stateOf(0),stage1=stateOf(1),toyWrapped=states.get(stage0)?.trace.phaseKind==='wrapped';
  const phases=[
    {name:'Holý pozemek · návrh',parts:[],description:'Navržený prázdný pozemek. Původní nativní pořadí stavů je uvedené samostatně; některé objekty jsou v něm již hotové.'},
    stage0?{name:toyWrapped?'Zabalený objekt':`Stav 0 · odečtený sprajt ${stage0}`,state:stage0,description:toyWrapped?'Uzavřený obal se zdrojovými pixely ze stavu 0.':'Základy odečtené z vlastního sprajtu stavu 0: zdivo, podlaha a sloupky, pokud je odečet obsahuje.'}
      :{name:'Odečtené obvodové zdi',parts:order.slice(0,1),description:'Stěny přesně podle odečtených rohů; výška z kresby.'},
    stage1?{name:toyWrapped?'Rozbalovaný objekt':`Stav 1 · odečtený sprajt ${stage1}`,state:stage1,description:toyWrapped?'Budova odhalená zčásti, s prostorovými zbytky obalu ze stavu 1.':'Skelet odečtený z vlastního sprajtu stavu 1: věnec holých zdí otevřený nahoře; otvory kresby jsou průhledné texely.'}
      :{name:middle.includes('roof')?'Zdi a střecha':order.length>1?'Hlavní hmoty':'Odečtené zdi',parts:middle,description:'Viditelné plochy nesou pixely kresby (jen tam, kde je jiná plocha tělesa nezakrývá), skryté zrcadlí viditelné.'},
    trace.priorFinishedSprite?{name:'Hotová stavba bez sněhu',state:trace.priorFinishedSprite,description:'Dokončená geometrie s původní texturou před zasněžením.'}
      :{name:'Hotová stavba',parts:all,description:'Všechny odečtené díly. Hotová stavba.'},
    {name:'Hotová stavba · dokončený podklad',parts:all,description:'Totéž těleso na dokončené parcele.'},
  ];
  const phaseGrounds=phases.map((p,i)=>groundsOf(i===4?native[3]:native[0],p.state?states.get(p.state):i>=3?finished:null));
  const nativeGrounds=native.map(n=>groundsOf(n,n.traced?finished:states.get(sourceOf(n))));
  const allFaces=[...quads,...[...states.values()].flatMap(s=>s.quads),...[...grounds.values()].flat()];
  const atlas=packAtlas(allFaces);
  const files=[],models=[];
  const write=(name,faces,groundFaces,extra)=>{
    const model={...preview,modules:[...new Set(faces.map(f=>f.part))].map(p=>({kind:p,bounds:bounds(faces.filter(q=>q.part===p)),material:p.startsWith('roof')?'roof':'wall'})),parts:[mesh(faces,atlas,sprite.id),mesh(groundFaces,atlas,groundFaces[0].sprite.id)],material_source:sprite.id,...extra};
    const file=`${id}-${name}.json`;
    fs.writeFileSync(path.join(output,file),JSON.stringify(model)+'\n');
    fs.writeFileSync(path.join(output,file.replace('.json','.obj')),
      wavefrontOBJ(model,id,'OpenGFX 8.0 pixels on a solid traced from the sprite; GPL-2.0-only'));
    files.push(file);models.push(model);return file;
  };
  const faceSet=names=>quads.filter(q=>names.includes(q.part));
  const stateFaces=spr=>states.get(spr).quads;
  const nativeName=n=>n.traced?'Hotová stavba':sourceOf(n)===trace.priorFinishedSprite?'Hotová stavba bez sněhu'
    :n.traced_state?.acceptance==='SOURCE_EMPTY'?'Holý pozemek · průhledný sprajt'
    :toyWrapped?(n.state===0?'Zabalený objekt':'Rozbalovaný objekt')
    :states.has(sourceOf(n))?`Stav ${n.state} · ${states.get(sourceOf(n)).quads.length?'odečtený sprajt':'podklad ze sprajtu'} ${n.source_sprite}`:n.source_sprite?`Stav ${n.state} · sprajt ${n.source_sprite} neodečten`:'Holý pozemek';
  const phaseFiles=phases.map((p,i)=>write(`phase-${i}`,p.state?stateFaces(p.state):faceSet(p.parts),phaseGrounds[i],{stage:i,name:p.name,material_source:p.state??sprite.id}));
  const nativeFiles=native.map((n,i)=>write(`native-${n.state}`,n.traced?faceSet(all):states.has(sourceOf(n))?stateFaces(sourceOf(n)):[],nativeGrounds[i],{stage:n.traced?4:states.has(sourceOf(n))?n.state+1:0,name:nativeName(n),native_state:n.state,material_source:n.source_sprite}));
  fs.writeFileSync(path.join(output,'atlas.png'),encodePNG(atlas));
  fs.writeFileSync(path.join(output,`${id}.mtl`),'newmtl OpenGFX\nKd 1 1 1\nd 1\nmap_Kd atlas.png\n');
  const sourceImages=new Map([sprite,original,...[...states.values()].map(s=>s.sprite),...groundSources.values()]
    .flatMap(s=>s.layers?.map(layer=>layer.sprite)??[s]).map(s=>[s.id,s]));
  const sources=[...sourceImages.values()].map(s=>({source_sprite:s.id,source_file:s.meta.file,sha256:sha(s.bytes),origin:s.meta.origin,version:'8.0',license:'GPL-2.0-only',source_rect:[0,0,s.width,s.height]}));
  for(const s of sourceImages.values())fs.writeFileSync(path.join(output,`source-${s.id}.png`),s.bytes);
  const lock=JSON.parse(fs.readFileSync(path.join(root,'tools/world3d/opengfx-8.0.lock.json'),'utf8'));
  const pin=lock.files.find(f=>f.path==='ogfx1_base.grf');
  for(const name of ['license.txt','readme.txt'])try{fs.copyFileSync(path.join(root,lock.source_directory,name),path.join(output,name==='license.txt'?'LICENSE.txt':'OpenGFX-README.txt'));}catch{}
  const r=v=>+v.toFixed(3);
  const manifest={schema:1,object:id,...(appearance?{appearance}:{}),version:'OpenGFX 8.0',license:'GPL-2.0-only',source_grf_sha256:pin?.sha256,
    source_table_sha256:sha(fs.readFileSync(path.join(root,'src/table/town_land.h'))),
    primary_sprite:native.find(n=>n.traced).source_sprite,
    reference_sprites:[...new Set(tileEntries.flatMap(rows=>(appearance?rows.slice(first,first+4):rows).map(e=>number(e[2])).filter(id=>id>0)))].map(id=>({id,climate:sourceImages.get(id)?.meta.climate??trace.climate??0,title:id===sprite.id||id===trace.pairedSprite?'Původní dokončený objekt':id===trace.priorFinishedSprite?'Původní dokončený objekt bez sněhu':native.some(n=>n.source_sprite===id||n.tile_sprites?.some(t=>t.source_sprite===id))?'Původní stavební stav':'Původní alternativní orientace'})),
    atlas:{file:'atlas.png',width:atlas.width,height:atlas.height},scale:atlas.scale,filter:'nearest',sources,
    uv_density:trace.uvDensity??2,
    texture_pages:allFaces.map(f=>({material:f.kind,source_sprite:f.source_sprites?.[0]??f.sprite?.id??sprite.id,source_sprites:f.source_sprites,surface:f.kind,atlas_rect:f.atlas_rect,
      texels:[f.texture.width,f.texture.height],from_drawing:f.seen&&!f.borrowed_from,coverage_from_drawing:f.coverage_from_drawing??null,hidden_by_solid:f.hidden_by_solid??null,openings:f.openings??null,borrowed_from:f.borrowed_from,borrowed_surfaces:f.borrowed_surfaces,borrow_mode:f.borrow_mode,...(f.state_sprite?{state_sprite:f.state_sprite}:{})})),
    phases:phases.map((p,i)=>({name:p.name,reference:p.state??sprite.id,description:p.description,file:phaseFiles[i]})),
    native:native.map((n,i)=>({...n,file:nativeFiles[i],name:nativeName(n)+(n.traced&&i===3?' · dokončený podklad':'')})),
    trace:{method:'docs/development/sprite-trace-procedure-2026-11-08.md',sprite_offset:sprite.meta.offset,geometry_sprite:original.id,geometry:Object.fromEntries(Object.entries(geometry).filter(([,v])=>typeof v==='number').map(([k,v])=>[k,r(v)])),
      ...(trace.terrain?{silhouette_excludes_ground:true,silhouette_iou_with_ground:summary.silhouette_iou_with_ground}:{}),...(tiles.length>1?{tiles}:{}),
      silhouette_iou_read:r(fit_read),silhouette_iou_snapped:r(fit),faces:quads.length,faces_from_drawing:quads.filter(q=>q.seen).length,faces_borrowed:quads.filter(q=>!q.seen).length,
      triangles:quads.reduce((n,q)=>n+(q.corners.length===4?2:1),0),native_box:house.draws[first+3].slice(0,5)},
    assumptions:[...(trace.reviewNote?[trace.reviewNote]:[]),'Visible faces carry the drawing de-sheared (ADR-017) where no other face of the solid hides them; the hidden share is recorded per page and filled from the face\'s own pixels. Faces the drawing does not show carry a facing-away face of the same part mirrored and are listed as borrowed.',
      'Proportions are read from the sprite by inverting the game projection, then registered within half a pixel with the topology fixed; the silhouette match against the drawing is recorded in trace.',
      'Unlit: the artist\'s shading is already in the pixels. Nearest upscaling adds no image detail.',
      'Axes follow the sprite projection (x right-down, z left-down). The engine presenter maps its z to the sprite x; swap x and z when feeding the game.',
      'Construction states with their own drawing are their own traced solids (native[].traced_state): a ring of walls around a floor, or a bare frame open at the top; wall thickness and floor height do not show in the silhouette and are read from the top band and the inner corner. Posts and scaffold poles are not read. States without a trace are exported as ground only and named so; nothing is invented for them.',
      'Foundations (native state 0) are accepted below the 0.95 silhouette bar by user decision of 8. 11. 2026: their drawings mix low walls, scaffold posts inside the silhouette and dirt drawn flat, which no solid reproduces; the measured match stays recorded per state (traced_state.acceptance). Frames (state 1) and finished houses keep the bar.',
      'Transparent pixels the outline encloses (window holes of a frame, gaps between rafters) are openings: transparent texels the renderer discards, not notches in the solid. The silhouette match is measured against the outline with those holes closed, except where the holes are bare ground inside a ring.'],
    acceptance:'CATALOG_ONLY_PENDING_VISUAL_REVIEW'};
  fs.writeFileSync(path.join(output,'manifest.json'),JSON.stringify(manifest,null,2)+'\n');
  return manifest;
}

if(import.meta.url===`file://${process.argv[1]}`){
  const rootId=Number(process.argv[2]||25);
  const output=path.resolve(process.argv[3]||path.join(root,'build/v2/SPRITE-TRACE-20261108/proposal',`house-${rootId}`));
  const m=exportHouse(rootId,output,Number(process.argv[4]||0));
  console.log(JSON.stringify({output,atlas:m.atlas,trace:m.trace,pages:m.texture_pages.length},null,1));
}
