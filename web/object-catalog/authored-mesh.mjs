// GPL-2.0-only. Box modules for individually authored catalog studies.
export function authoredMesh(materials,bounds){
  const mesh={positions:[],normals:[],colours:[],uv0:[],indices:[],source_pixels:[]},modules=[];
  function box(x0,y0,z0,x1,y1,z1,material,kind,faceMaterials){
    if(x1<=x0||y1<=y0||z1<=z0)return;
    const p=[[x0,y0,z0],[x1,y0,z0],[x1,y1,z0],[x0,y1,z0],[x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]],faces=[[1,2,6,5],[4,7,3,0],[7,6,2,3],[0,1,5,4],[5,6,7,4],[0,3,2,1]],normals=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
    for(let f=0;f<6;f++){
      const role=faceMaterials?.[f]??material,m=materials[role];
      if(!m)throw Error('Unknown material '+role);
      const offset=mesh.positions.length;for(const v of faces[f]){mesh.positions.push(p[v]);mesh.normals.push(normals[f]);mesh.colours.push([1,1,1,1]);mesh.uv0.push([0,0]);mesh.source_pixels.push([m.source_sprite,m.source_rect[0],m.source_rect[1]]);}for(const i of [0,1,2,0,2,3])mesh.indices.push(offset+i);
    }
    modules.push({kind,bounds:[[x0,y0,z0],[x1,y1,z1]],material,...(faceMaterials?{faceMaterials}:{})});
    return mesh.positions.length-24;
  }
  // Open structural bays, recessed glass and separate cornices, rather than decals on a solid box.
  function block({x0,z0,x1,z1,floors,pitch=.15,base=.025,bays=[4,4,4,4],paint='wall',stage,kind='block'}){
    const count=stage===0?0:stage===1?Math.ceil(floors/2):floors,top=base+count*pitch;
    function wall(side,a,b,y0,y1,inset,depth,material,name){
      if(side===0)box(x0+a*(x1-x0),y0,z1-inset-depth,x0+b*(x1-x0),y1,z1-inset,material,name);
      if(side===1)box(x1-inset-depth,y0,z1-b*(z1-z0),x1-inset,y1,z1-a*(z1-z0),material,name);
      if(side===2)box(x1-b*(x1-x0),y0,z0+inset,x1-a*(x1-x0),y1,z0+inset+depth,material,name);
      if(side===3)box(x0+inset,y0,z0+a*(z1-z0),x0+inset+depth,y1,z0+b*(z1-z0),material,name);
    }
    box(x0,0,z0,x1,base,z1,'foundation',kind+'-foundation');
    for(let side=0;side<4;side++){
      if(!count){wall(side,0,1,base,base+.055,0,.035,'foundation',kind+'-foundation-wall');continue;}
      for(let bay=0;bay<=bays[side];bay++){const u=bay/bays[side];wall(side,Math.max(0,u-.035),Math.min(1,u+.035),base,top,0,.035,paint,kind+'-column');}
      for(let level=0;level<=count;level++)wall(side,0,1,Math.max(base,base+level*pitch-.038),Math.max(base+.001,base+level*pitch),0,.035,paint,kind+'-band');
      for(let level=0;level<count;level++)for(let bay=0;bay<bays[side];bay++)if(stage===4||(stage===3&&level<count-1))wall(side,bay/bays[side]+.035,(bay+1)/bays[side]-.035,base+level*pitch+.004,base+(level+1)*pitch-.038,.032,.008,'glass',kind+'-glass');
    }
    for(let level=1;level<count;level++)box(x0+.035,base+level*pitch-.012,z0+.035,x1-.035,base+level*pitch,z1-.035,'slab',kind+'-slab');
    return top;
  }
  function finish(stage,name){return {parts:[mesh],modules,stage,name,style:'manually-authored-structural-modules',preview_bounds:bounds,preview_elevation:Math.PI/6,unlit:false,proposal:true};}
  return {box,block,finish};
}
