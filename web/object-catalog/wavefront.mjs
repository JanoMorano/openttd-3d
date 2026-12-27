/** Serialize the same geometry and atlas coordinates used by the catalog preview. */
export function wavefrontOBJ(model,object,description){
  const lines=[`# ${description}`,`mtllib ${object}.mtl`,'usemtl OpenGFX'];
  let offset=1;
  for(const part of model.parts){
    for(const position of part.positions)lines.push('v '+position.join(' '));
    // OBJ's texture origin is the lower left. Atlas rows start at the upper left.
    for(const [u,v] of part.uv0)lines.push(`vt ${u} ${1-v}`);
    for(const normal of part.normals)lines.push('vn '+normal.join(' '));
    for(let i=0;i<part.indices.length;i+=3){
      const corners=part.indices.slice(i,i+3).map(index=>{
        const vertex=index+offset;
        return `${vertex}/${vertex}/${vertex}`;
      });
      lines.push('f '+corners.join(' '));
    }
    offset+=part.positions.length;
  }
  return lines.join('\n')+'\n';
}
