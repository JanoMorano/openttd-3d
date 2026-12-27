// GPL-2.0-only. Apply native sprite UVs to unobstructed faces of authored boxes.
import {surfaceAt} from './sprite-trace.mjs';
import {project} from './sprite-skin-prototype.mjs';

export function projectAuthoredFaces(part, source, offset, atlasRect, scale, atlas) {
  const imagePoint = point => project(point).map((coordinate, axis) => coordinate - offset[axis]);
  const faces = [];
  for (let first = 0; first < part.positions.length; first += 4) {
    const corners = part.positions.slice(first, first + 4).map(([x, y, z]) => [x * 16, y * 32, z * 16]);
    const projected = corners.map(imagePoint);
    const xs = projected.map(([x]) => x), ys = projected.map(([, y]) => y);
    faces.push({first, corners, normal: part.normals[first], projected,
      bounds:[Math.min(...xs),Math.min(...ys),Math.max(...xs),Math.max(...ys)]});
  }

  const [left, top] = atlasRect;
  const [width, height] = [source.width, source.height];
  let projectedFaces = 0;
  for (const face of faces) {
    if (face.normal.reduce((sum, value) => sum + value, 0) <= 0) continue;
    const {projected,bounds:[minX,minY,maxX,maxY]} = face;
    const [x0,y0,x1,y1] = face.bounds.map(Math.floor);
    if (x0 < 0 || x1 >= width || y0 < 0 || y1 >= height) continue;
    const area = projected.reduce((sum, [x, y], i) => {
      const [nextX, nextY] = projected[(i + 1) % projected.length];
      return sum + x * nextY - nextX * y;
    }, 0);
    if (Math.abs(area) < 1e-8) continue;
    const edges = projected.map(([x, y], i) => {
      const [nextX, nextY] = projected[(i + 1) % projected.length];
      const nx = (y - nextY) * Math.sign(area), ny = (nextX - x) * Math.sign(area);
      return {nx, ny, edge: nx * x + ny * y};
    });
    // Test the full unit pixel cell where it intersects the projected face.
    // A transparent corner of the bounding rectangle need not touch the face.
    let opaque = true;
    for (let y = y0; opaque && y <= y1; y++) for (let x = x0; x <= x1; x++) {
      if (source.rgba[(y * width + x) * 4 + 3] === 255) continue;
      const overlaps = edges.every(({nx, ny, edge}) =>
        nx * (x + (nx > 0 ? 1 : 0)) + ny * (y + (ny > 0 ? 1 : 0)) >= edge - 1e-8);
      if (overlaps) {
        opaque = false;
        break;
      }
    }
    if (!opaque) continue;

    const [a, b, , d] = face.corners;
    const nearby = faces.filter(({bounds:[left,top,right,bottom]})=>
      left<=maxX&&right>=minX&&top<=maxY&&bottom>=minY);
    let visible = true;
    for (const u of [.1, .3, .5, .7, .9]) for (const v of [.1, .3, .5, .7, .9]) {
      const point = a.map((value, axis) => value + (b[axis] - value) * u + (d[axis] - value) * v);
      const nearest = surfaceAt(project(point), nearby);
      if (nearest?.point[1] > point[1] + 1e-6) visible = false;
    }
    if (!visible) continue;

    const origins = projected.map(([x, y]) => {
      const px = Math.floor(x), py = Math.floor(y);
      if (!source.owner) return [source.id, px, py];
      const layer = source.owner(px, py);
      if (!layer) return null;
      const [sx, sy] = layer.sprite.meta.offset;
      return [layer.sprite.id, px + offset[0] - layer.dx - sx, py + offset[1] - layer.dy - sy];
    });
    if (origins.includes(null)) continue;
    for (const [corner, [x, y]] of projected.entries()) {
      const vertex = face.first + corner;
      const u = (left + x * scale) / atlas.width, v = (top + y * scale) / atlas.height;
      part.uv0[vertex] = [u, v];
      part.source_pixels[vertex] = source.owner ? origins[corner] : [source.id,
        Math.floor((u * atlas.width - left) / scale), Math.floor((v * atlas.height - top) / scale)];
    }
    projectedFaces++;
  }
  return projectedFaces;
}

// Compose partially exposed box faces into small atlas patches. The drawing
// supplies only the texels visible from its camera. Covered areas keep their
// existing material UVs, so overlapping balconies never stamp a lower face.
export function bakePartiallyExposedFaces(models, atlas, sourceFor){
  const patches=[];
  let left=1,top=atlas.height+1,row=0;
  for(const model of models){
    const part=model.parts[0],source=sourceFor(model.material_source),[ox,oy]=source.offset;
    const palette=new Map();
    for(let i=0;i<source.rgba.length;i+=4)if(source.rgba[i+3]===255)palette.set(source.rgba.readUInt32BE(i),i/4);
    const faces=[];
    for(let first=0;first<part.positions.length;first+=4){
      const corners=part.positions.slice(first,first+4).map(([x,y,z])=>[16*x,32*y,16*z]);
      const points=corners.map(project),xs=points.map(p=>p[0]),ys=points.map(p=>p[1]);
      faces.push({first,corners,bounds:[Math.min(...xs),Math.min(...ys),Math.max(...xs),Math.max(...ys)]});
    }
    model.partially_projected_faces=0;
    for(const {first,corners:[a,b,,d],bounds:[x0,y0,x1,y1]} of faces){
      if(part.normals[first].reduce((s,n)=>s+n,0)<=0)continue;
      if(part.uv0[first][1]*atlas.height<source.materialTop)continue;
      const span=(p,q)=>Math.hypot(p[0]-q[0],(p[1]-q[1])/2,p[2]-q[2]);
      const width=Math.max(2,Math.ceil(span(a,b)*4)),height=Math.max(2,Math.ceil(span(a,d)*4));
      const nearby=faces.filter(({bounds:[l,t,r,h]})=>l<=x1&&r>=x0&&t<=y1&&h>=y0);
      const rgba=Buffer.alloc(width*height*4),origins=new Uint32Array(width*height),uv=part.uv0.slice(first,first+4);
      let drawn=0;
      for(let y=0;y<height;y++)for(let x=0;x<width;x++){
        const u=(x+.5)/width,v=(y+.5)/height,at=y*width+x;
        const p=a.map((n,k)=>n+u*(b[k]-n)+v*(d[k]-n)),screen=project(p);
        const sx=Math.floor(screen[0]-ox),sy=Math.floor(screen[1]-oy),src=sy*source.width+sx;
        if(sx>=0&&sx<source.width&&sy>=0&&sy<source.height&&source.rgba[src*4+3]===255&&
          surfaceAt(screen,nearby)?.point[1]<=p[1]+1e-6){
          rgba.set(source.rgba.subarray(src*4,src*4+4),at*4);origins[at]=src;drawn++;
        }else{
          const [tx,ty]=uv[0].map((n,k)=>n+u*(uv[1][k]-n)+v*(uv[3][k]-n));
          const sample=(Math.floor(ty*atlas.height)*atlas.width+Math.floor(tx*atlas.width))*4;
          rgba.set(atlas.rgba.subarray(sample,sample+4),at*4);
          origins[at]=palette.get(atlas.rgba.readUInt32BE(sample));
        }
      }
      if(!drawn)continue;
      if(left+width>=atlas.width){left=1;top+=row;row=0;}
      patches.push({part,first,left,top,width,height,rgba,origins,source});
      left+=width+2;row=Math.max(row,height+2);model.partially_projected_faces++;
    }
  }
  if(!patches.length)return atlas;
  const height=top+row,rgba=Buffer.alloc(atlas.width*height*4);
  atlas.rgba.copy(rgba);
  for(const model of models)for(const part of model.parts)part.uv0=part.uv0.map(([u,v])=>[u,v*atlas.height/height]);
  for(const patch of patches){
    const {part,first,left,top,width:w,height:h,source,origins}=patch;
    for(let y=0;y<h;y++)patch.rgba.copy(rgba,((top+y)*atlas.width+left)*4,y*w*4,(y+1)*w*4);
    for(const [i,[x,y]] of [[0,0],[w-1,0],[w-1,h-1],[0,h-1]].entries()){
      const pixel=origins[y*w+x];
      part.uv0[first+i]=[(left+x+.5)/atlas.width,(top+y+.5)/height];
      part.source_pixels[first+i]=[source.id,pixel%source.width,Math.floor(pixel/source.width)];
    }
  }
  return {...atlas,height,rgba};
}
