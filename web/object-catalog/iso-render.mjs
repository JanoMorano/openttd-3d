// GPL-2.0-only. Shared isometric rasteriser for the catalog's measuring tools.
//
// Catalog meshes are y-up with x/z spanning one tile, which maps onto OpenTTD's
// own transform (src/viewport.cpp RemapCoords) as wx=z*16, wy=x*16, wz=y*sy:
//   screen.x = (x - z) * 32        screen.y = (x + z) * 16 - y * sy
// `azimuth` turns the object a quarter turn at a time about the tile's centre,
// which is what the renderer's four camera yaws show.
import assert from 'node:assert/strict';

/** Quarter turns about the tile centre, in the mesh's own x/z plane. */
export function turn([x,y,z],azimuth){
  switch(((azimuth%4)+4)%4){
    case 1:return [z,y,1-x];
    case 2:return [1-x,y,1-z];
    case 3:return [1-z,y,x];
    default:return [x,y,z];
  }
}

/**
 * A face is authentic only where the sprite actually saw it. The source view
 * looks along (1,1,2) in world units, so a catalog normal (nx,ny,nz) maps to
 * world (nz,nx,ny) and the test is nz+nx+2*ny > 0. Everything else carries
 * texture projected from a surface the artist never drew from this side.
 */
export const authentic=([nx,ny,nz])=>nz+nx+2*ny>1e-9;

/**
 * Rasterise a catalog mesh with a depth buffer, sampling repeating patches or uv0.
 * @param frame {left,top,width,height} in screen pixels.
 * @returns rgba plus a per-pixel mask of fabricated (never-observed) surface.
 */
export function render(model,atlas,frame,{sy=16,azimuth=0}={}){
  assert(frame.width>0&&frame.height>0,'Empty frame');
  const rgba=Buffer.alloc(frame.width*frame.height*4);
  const fabricated=new Uint8Array(frame.width*frame.height);
  const depth=new Float64Array(frame.width*frame.height).fill(-Infinity);
  for(const part of model.parts){
    const turned=part.positions.map(v=>turn(part.instance?[0,1,2].map(r=>v.reduce((n,c,k)=>n+c*part.instance[r*4+k],part.instance[r*4+3])):v,azimuth));
    const screen=turned.map(v=>[(v[0]-v[2])*32-frame.left,(v[0]+v[2])*16-v[1]*sy-frame.top,(v[0]+v[2])*16+2*v[1]*sy]);
    for(let i=0;i<part.indices.length;i+=3){
      const t=[part.indices[i],part.indices[i+1],part.indices[i+2]],p=t.map(j=>screen[j]);
      const area=(p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(p[1][1]-p[0][1]);
      if(Math.abs(area)<1e-9)continue;
      // Authenticity is a property of the unturned surface, not of this view.
      const made=part.normals?.[t[0]]?!authentic(part.normals[t[0]]):false;
      const x0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[0])))),x1=Math.min(frame.width-1,Math.ceil(Math.max(...p.map(v=>v[0]))));
      const y0=Math.max(0,Math.floor(Math.min(...p.map(v=>v[1])))),y1=Math.min(frame.height-1,Math.ceil(Math.max(...p.map(v=>v[1]))));
      for(let y=y0;y<=y1;y++)for(let x=x0;x<=x1;x++){
        const px=x+.5,py=y+.5;
        const w0=((p[1][0]-px)*(p[2][1]-py)-(p[2][0]-px)*(p[1][1]-py))/area;
        const w1=((p[2][0]-px)*(p[0][1]-py)-(p[0][0]-px)*(p[2][1]-py))/area;
        const w2=1-w0-w1;
        if(w0<0||w1<0||w2<0)continue;
        const d=w0*p[0][2]+w1*p[1][2]+w2*p[2][2],at=y*frame.width+x;
        if(d<=depth[at])continue;
        const rect=part.uv_rect&&[0,1,2,3].map(k=>w0*part.uv_rect[t[0]][k]+w1*part.uv_rect[t[1]][k]+w2*part.uv_rect[t[2]][k]);
        const uv=rect?.[2]>0?[0,1].map(k=>{const repeat=w0*part.uv_repeat0[t[0]][k]+w1*part.uv_repeat0[t[1]][k]+w2*part.uv_repeat0[t[2]][k];return rect[k]+(repeat-Math.floor(repeat))*rect[k+2];}):[0,1].map(k=>w0*part.uv0[t[0]][k]+w1*part.uv0[t[1]][k]+w2*part.uv0[t[2]][k]);
        const ax=Math.max(0,Math.min(atlas.width-1,Math.floor(uv[0]*atlas.width)));
        const ay=Math.max(0,Math.min(atlas.height-1,Math.floor(uv[1]*atlas.height)));
        const src=(ay*atlas.width+ax)*4;
        // A surface may overhang what the artist drew. Those texels are
        // transparent and must stay transparent, not come out as black fringe.
        if(atlas.rgba[src+3]<128)continue;
        depth[at]=d;
        for(let k=0;k<3;k++)rgba[at*4+k]=Math.round(atlas.rgba[src+k]*(part.colours?.[t[0]]?.[k]??1));
        rgba[at*4+3]=255;fabricated[at]=made?1:0;
      }
    }
  }
  return {...frame,rgba,fabricated};
}

/** Coverage mask of a world-unit mesh, with no texture and no depth. */
export function silhouetteOf(mesh,frame){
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

/** Enlarge with nearest neighbour; the tools only ever show pixel art. */
export function enlarge({width,height,rgba},scale){
  const w=width*scale,h=height*scale,out=Buffer.alloc(w*h*4);
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){
    const s=(Math.floor(y/scale)*width+Math.floor(x/scale))*4;rgba.copy(out,(y*w+x)*4,s,s+4);
  }
  return {width:w,height:h,rgba:out};
}

/** Lay images side by side with a gap, for contact sheets. */
export function strip(images,gap=2){
  const width=images.reduce((n,i)=>n+i.width,0)+gap*(images.length-1);
  const height=Math.max(...images.map(i=>i.height)),rgba=Buffer.alloc(width*height*4);
  let at=0;
  for(const image of images){
    for(let y=0;y<image.height;y++)for(let x=0;x<image.width;x++){
      const s=(y*image.width+x)*4;image.rgba.copy(rgba,((height-image.height+y)*width+at+x)*4,s,s+4);
    }
    at+=image.width+gap;
  }
  return {width,height,rgba};
}
