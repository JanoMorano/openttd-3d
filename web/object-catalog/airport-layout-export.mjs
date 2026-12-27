// GPL-2.0-only. Compose static traced airport tiles in the native layout.
const MAX_ATLAS_SIDE=4096;

function placeAtlases(tiles){
  const pages=[...tiles.values()];
  const columns=Math.ceil(Math.sqrt(pages.length));
  const cellW=Math.max(...pages.map(({atlas})=>atlas.width/2));
  const cellH=Math.max(...pages.map(({atlas})=>atlas.height/2));
  const width=cellW*columns,height=cellH*Math.ceil(pages.length/columns);
  if(width<=MAX_ATLAS_SIDE&&height<=MAX_ATLAS_SIDE){
    for(const [i,tile] of pages.entries()){
      tile.u=i%columns*cellW;
      tile.v=Math.floor(i/columns)*cellH;
    }
    return {width,height,step:2};
  }

  // Keep the existing small atlases reproducible. Pack larger ones by descending
  // page height, reducing replicated texels only if the first packing is too tall.
  pages.sort((a,b)=>b.atlas.height-a.atlas.height);
  for(const step of [2,4]){
    let x=0,y=0,lineHeight=0,right=0;
    for(const tile of pages){
      const w=tile.atlas.width/step,h=tile.atlas.height/step;
      if(x+w>MAX_ATLAS_SIDE){x=0;y+=lineHeight;lineHeight=0;}
      tile.u=x;
      tile.v=y;
      x+=w;
      right=Math.max(right,x);
      lineHeight=Math.max(lineHeight,h);
    }
    if(right<=MAX_ATLAS_SIDE&&y+lineHeight<=MAX_ATLAS_SIDE)return {width:right,height:y+lineHeight,step};
  }
  throw new Error('Airport layout exceeds the catalog atlas size');
}

export function assembleAirportLayout(layout,buildTile,textureFile){
  const tiles=new Map();
  for(const [,,id] of layout)if(!tiles.has(id))tiles.set(id,buildTile(id));

  // Each source texel was replicated at least four times on both axes.
  const {width,height,step}=placeAtlases(tiles);
  const rgba=Buffer.alloc(width*height*4);
  for(const tile of tiles.values()){
    const {width:w,height:h,rgba:source}=tile.atlas;
    for(let y=0;y<h/step;y++)for(let x=0;x<w/step;x++){
      const from=(y*step*w+x*step)*4,to=((tile.v+y)*width+tile.u+x)*4;
      source.copy(rgba,to,from,from+4);
    }
  }
  // The catalog's X and Z correspond to OpenTTD's Y and X respectively.
  const parts=layout.flatMap(([x,y,id])=>{
    const {model,atlas,u,v}=tiles.get(id);
    return model.parts.map(part=>({...part,name:`${x},${y}:${part.name}`,
      positions:part.positions.map(([px,py,pz])=>[px+y,py,pz+x]),
      uv0:part.uv0.map(([s,t])=>[(s*atlas.width/step+u)/width,(t*atlas.height/step+v)/height]),
    }));
  });
  const positions=parts.flatMap(part=>part.positions);
  const preview_bounds=[Math.min,Math.max].map(extreme=>[0,1,2].map(axis=>extreme(...positions.map(p=>p[axis]))));
  return {model:{parts,trace:{layout,triangles:parts.reduce((n,p)=>n+p.indices.length/3,0)},
    style:'traced-from-sprite',texture_file:textureFile,preview_bounds,
    preview_elevation:Math.PI/6,unlit:true,proposal:true},atlas:{width,height,rgba}};
}
