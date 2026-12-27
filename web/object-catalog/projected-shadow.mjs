// GPL-2.0-only. The native vehicle shadow darkens the destination under its sprite mask.
export function groundShadow(sprite,textureFile){
  const {width,height,rgba}=sprite,[left,top]=sprite.meta.offset;
  const corners=[[0,0],[width,0],[width,height],[0,height]];
  const positions=corners.map(([column,row])=>{
    const sx=left+column,sy=top+row;
    return [.5+(sy+sx/2)/32,0,.5+(sy-sx/2)/32];
  });
  const parts=[{name:'ground-shadow',positions,normals:corners.map(()=>[0,1,0]),
    colours:corners.map(()=>[1,1,1,1]),uv0:[[0,0],[1,0],[1,1],[0,1]],indices:[0,1,2,0,2,3]}];
  // BlitterMode::Transparent for an opaque source pixel uses 192/256 of
  // the existing colour. The source RGB is preserved only as provenance.
  return {model:{parts,texture_file:textureFile,style:'traced-from-sprite',unlit:true,proposal:true,shadow_opacity:.25,
    trace:{sprite:sprite.id,sprite_offset:sprite.meta.offset,projection:'native shadow mask at ground level'}},
    atlas:{width,height,rgba}};
}
