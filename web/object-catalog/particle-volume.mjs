// GPL-2.0-only. Volumes from the opaque pixels of an OpenGFX particle frame.
import {faceNormal} from './sprite-skin-prototype.mjs';

const noise=(x,y)=>(Math.imul(Math.imul(x,0x632be5ab)^Math.imul(y,0x85157af5),0x9e3779b1)>>>0)/2**32-.5;

function depthOffset(u,v,width){
  const x=Math.floor(u/5),y=Math.floor(v/5),s=u/5-x,t=v/5-y;
  const low=(1-s)*noise(x,y)+s*noise(x+1,y);
  const high=(1-s)*noise(x,y+1)+s*noise(x+1,y+1);
  return width/8*((1-t)*low+t*high+.6*noise(u,v));
}

export function voxelParticle(sprite,textureFile){
  const {width,height,rgba}=sprite;
  const stride=width+2;
  const distance=new Uint16Array(stride*(height+2));
  for(let y=0;y<height;y++)for(let x=0;x<width;x++)if(rgba[(y*width+x)*4+3]){
    distance[(y+1)*stride+x+1]=Math.min(width,height)+1;
  }
  // An eight-neighbour distance to transparent space gives solid puffs a
  // thicker centre, while distant sparks remain separate little volumes.
  for(let i=stride+1;i<distance.length-stride;i++)if(distance[i]){
    distance[i]=Math.min(distance[i],1+Math.min(distance[i-1],distance[i-stride-1],distance[i-stride],distance[i-stride+1]));
  }
  for(let i=distance.length-stride-2;i>stride;i--)if(distance[i]){
    distance[i]=Math.min(distance[i],1+Math.min(distance[i+1],distance[i+stride-1],distance[i+stride],distance[i+stride+1]));
  }
  // Corner order is top, right, bottom, left in image space.
  const edges=[[0,1,-stride],[1,2,1],[2,3,stride],[3,0,-1]];
  const [offsetX,offsetY]=sprite.meta.offset;
  const part={name:'particle-volume',positions:[],normals:[],colours:[],indices:[],uv0:[],source_pixels:[]};
  let occupied=0,maxDepth=0;
  // The offset is measured along the source viewing ray, so each column
  // keeps its original screen pixel. The same coordinates seed every frame.
  const offsets=new Float64Array(distance.length);
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const index=(y+1)*stride+x+1;
    if(distance[index])offsets[index]=depthOffset(offsetX+x,offsetY+y,width);
  }
  const halves=value=>value*.5;
  const point=([u,v],d)=>[8+u/4+d,2*d-v,8-u/4+d];
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const index=(y+1)*stride+x+1,depth=halves(distance[index]);
    if(!depth)continue;
    occupied++;
    maxDepth=Math.max(maxDepth,depth*2);
    const u=offsetX+x,v=offsetY+y;
    const corners=[[u,v],[u+1,v],[u+1,v+1],[u,v+1]];
    const uv=[(x+.5)/width,(y+.5)/height];
    const add=points=>{
      const base=part.positions.length,normal=faceNormal(...points);
      for(const [x0,y0,z0] of points){
        part.positions.push([x0/16,y0/32,z0/16]);
        part.normals.push(normal);
        part.colours.push([1,1,1,1]);
        part.uv0.push(uv);
        part.source_pixels.push([sprite.id,x,y]);
      }
      part.indices.push(base,base+1,base+2,base,base+2,base+3);
    };
    const low=offsets[index]-depth,high=offsets[index]+depth;
    add(corners.map(c=>point(c,low)));
    add([...corners].reverse().map(c=>point(c,high)));
    for(const [a,b,offset] of edges){
      const neighbour=index+offset,inner=halves(distance[neighbour]);
      const side=(low,high)=>add([point(corners[b],low),point(corners[a],low),point(corners[a],high),point(corners[b],high)]);
      if(!inner){side(low,high);continue;}
      // Emit only the exposed portions of the side next to the adjacent column.
      const end=Math.min(high,offsets[neighbour]-inner),start=Math.max(low,offsets[neighbour]+inner);
      if(end>low)side(low,end);
      if(high>start)side(start,high);
    }
  }
  return {model:{parts:[part],texture_file:textureFile,style:'traced-from-sprite',unlit:true,proposal:true,
    trace:{sprite:sprite.id,sprite_offset:sprite.meta.offset,occupied_pixels:occupied,max_depth:maxDepth,triangles:part.indices.length/3}},
    atlas:{width,height,rgba}};
}
