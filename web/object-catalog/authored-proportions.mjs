// Positive axis scaling of authored modules, before source UV compilation.
export function resizeAuthored(model,[sx,sy,sz],pivot=0,base=0){
  const y=v=>pivot?(v<=pivot?v/pivot*base:base+(v-pivot)*sy):v*sy;
  const point=p=>[.5+(p[0]-.5)*sx,y(p[1]),.5+(p[2]-.5)*sz];
  const bounds=model.preview_bounds.map(point);
  for(const k of [0,2]){bounds[0][k]=Math.min(0,bounds[0][k]);bounds[1][k]=Math.max(1,bounds[1][k]);}
  const normal=([x,y,z])=>{
    const n=[x/sx,y/sy,z/sz],length=Math.hypot(...n);
    return n.map(v=>v/length);
  };
  return {...model,preview_bounds:bounds,parts:model.parts.map(p=>({...p,positions:p.positions.map(point),normals:p.normals.map(normal)})),
    modules:model.modules.map(m=>({...m,bounds:m.bounds.map(point)}))};
}
