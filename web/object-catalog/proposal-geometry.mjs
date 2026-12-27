// Automatic material study on existing volumes; NOT a recovered 3D building recipe.
const linear=v=>v<=.04045?v/12.92:Math.pow((v+.055)/1.055,2.4);
export function buildDraft(model,images){
  const candidates=[];
  for(const image of images){
    const step=Math.max(1,Math.ceil(Math.sqrt(image.width*image.height/Math.max(1,Math.floor(1024/images.length)))));
    for(let y=0;y<image.height;y+=step)for(let x=0;x<image.width;x+=step){
      let w=Math.min(4,image.width-x),h=Math.min(4,image.height-y);
      const opaque=()=>Array.from({length:h},(_,dy)=>Array.from({length:w},(_,dx)=>image.rgba[((y+dy)*image.width+x+dx)*4+3]===255).every(Boolean)).every(Boolean);
      if(!opaque()){w=1;h=1;if(!opaque())continue;}
      const colour=[0,0,0];for(let dy=0;dy<h;dy++)for(let dx=0;dx<w;dx++)for(let k=0;k<3;k++)colour[k]+=linear(image.rgba[((y+dy)*image.width+x+dx)*4+k]/255)/(w*h);
      candidates.push({image,x,y,w,h,colour});
    }
  }
  if(!candidates.length)return {model:structuredClone(model),atlas:null,patches:[],status:'needs-uv'};
  const used=[],lookup=new Map(),cache=new Map();
  function choose(colour){
    const key=colour.map(c=>Math.round(Math.max(0,Math.min(1,c))*15)).join(',');
    if(!cache.has(key)){
      let best=0,distance=Infinity;for(let i=0;i<candidates.length;i++){const d=candidates[i].colour.reduce((n,c,k)=>n+(c-colour[k])**2,0);if(d<distance){distance=d;best=i;}}
      if(!lookup.has(best)){lookup.set(best,used.length);used.push(candidates[best]);}cache.set(key,lookup.get(best));
    }return cache.get(key);
  }
  const parts=[];
  for(const p of model.parts){
    const out={...p,positions:[],normals:[],colours:[],uv0:[],uv_repeat0:[],uv_rect:[],indices:[]};delete out.tint;
    const world=p.positions.map(pos=>p.instance?[0,1,2].map(r=>pos.reduce((n,v,k)=>n+v*p.instance[r*4+k],p.instance[r*4+3])):pos);
    const min=[Infinity,Infinity,Infinity],max=[-Infinity,-Infinity,-Infinity];for(const v of p.positions)for(let k=0;k<3;k++){min[k]=Math.min(min[k],v[k]);max[k]=Math.max(max[k],v[k]);}
    for(let at=0;at<p.indices.length;at+=3){
      const ids=p.indices.slice(at,at+3),colour=[0,1,2].map(k=>ids.reduce((n,i)=>n+p.colours[i][k]*(p.tint?.[k]??1)/3,0)),slot=choose(colour);
      const a=p.positions[ids[0]],b=p.positions[ids[1]],c=p.positions[ids[2]],u=b.map((v,k)=>v-a[k]),v=c.map((v,k)=>v-a[k]);
      const cross=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]],axis=cross.map(Math.abs).indexOf(Math.max(...cross.map(Math.abs))),axes=[0,1,2].filter(k=>k!==axis);
      const wa=world[ids[0]],wu=world[ids[1]].map((v,k)=>v-wa[k]),wv=world[ids[2]].map((v,k)=>v-wa[k]),wc=[wu[1]*wv[2]-wu[2]*wv[1],wu[2]*wv[0]-wu[0]*wv[2],wu[0]*wv[1]-wu[1]*wv[0]];
      const worldAxis=wc.map(Math.abs).indexOf(Math.max(...wc.map(Math.abs))),worldAxes=[0,1,2].filter(k=>k!==worldAxis),patch=used[slot];
      for(const id of ids){const pos=p.positions[id];out.indices.push(out.positions.length);out.positions.push(pos);out.normals.push(p.normals[id]);out.colours.push([1,1,1,1]);out.uv0.push([slot,...axes.map(k=>(pos[k]-min[k])/(max[k]-min[k]||1))]);out.uv_repeat0.push(worldAxes.map((k,j)=>world[id][k]*40/(j===0?patch.w:patch.h)));}
    }parts.push(out);
  }
  const scale=8,tile=48,cols=Math.max(1,Math.ceil(Math.sqrt(used.length))),width=cols*tile,height=Math.max(1,Math.ceil(used.length/cols))*tile,rgba=Buffer.alloc(width*height*4);
  const patches=used.map((p,i)=>{
    const ax=(i%cols)*tile+scale,ay=Math.floor(i/cols)*tile+scale;
    for(let y=-scale;y<(p.h+1)*scale;y++)for(let x=-scale;x<(p.w+1)*scale;x++){
      const sx=p.x+Math.max(0,Math.min(p.w-1,Math.floor(x/scale))),sy=p.y+Math.max(0,Math.min(p.h-1,Math.floor(y/scale))),src=(sy*p.image.width+sx)*4;
      p.image.rgba.copy(rgba,((ay+y)*width+ax+x)*4,src,src+4);
    }
    return {source_sprite:p.image.source_sprite,source_file:p.image.source_file,sha256:p.image.sha256,source_rect:[p.x,p.y,p.w,p.h],atlas_rect:[ax,ay,p.w*scale,p.h*scale],source_texels_per_world_unit:40,adaptation:'Automatic material colour matching; world-axis projection repeated at 40 source texels per world unit on existing geometry; surface assignment needs review.'};
  });
  for(const p of parts)p.uv0=p.uv0.map(([slot,u,v])=>{const [x,y,w,h]=patches[slot].atlas_rect;p.uv_rect.push([(x+.5)/width,(y+.5)/height,(w-1)/width,(h-1)/height]);return [(x+.5+u*(w-1))/width,(y+.5+v*(h-1))/height];});
  return {model:{...model,parts},atlas:{width,height,rgba},patches,status:'automatic-uv'};
}
