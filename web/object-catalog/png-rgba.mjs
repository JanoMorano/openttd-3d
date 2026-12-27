// Local native-cache PNGs: RGBA8, non-interlaced. No external dependencies.
import assert from 'node:assert/strict';
import {inflateSync,deflateSync,crc32} from 'node:zlib';
const signature=Buffer.from([137,80,78,71,13,10,26,10]);
export function decodePNG(bytes){
  assert(bytes.subarray(0,8).equals(signature),'PNG signature');
  let width,height,ended=false;const data=[];
  for(let at=8;at<bytes.length;){
    const n=bytes.readUInt32BE(at),end=at+n+12;assert(end<=bytes.length,'PNG chunk bounds');
    const type=bytes.toString('ascii',at+4,at+8),b=bytes.subarray(at+8,end-4);
    assert.equal(crc32(bytes.subarray(at+4,end-4)),bytes.readUInt32BE(end-4),'PNG CRC');
    if(type==='IHDR'){width=b.readUInt32BE(0);height=b.readUInt32BE(4);assert.deepEqual([...b.subarray(8)],[8,6,0,0,0],'RGBA8 PNG required');assert(width>0&&height>0&&width*height<=16*1024*1024);}
    if(type==='IDAT')data.push(b);
    if(type==='IEND'){assert.equal(end,bytes.length);ended=true;break;}at=end;
  }
  assert(ended&&data.length&&width&&height,'Incomplete PNG');
  const stride=width*4,raw=inflateSync(Buffer.concat(data),{maxOutputLength:(stride+1)*height});
  assert.equal(raw.length,(stride+1)*height);const rgba=Buffer.alloc(stride*height);
  for(let y=0;y<height;y++){
    const filter=raw[y*(stride+1)];assert(filter<=4,'PNG filter');
    for(let x=0;x<stride;x++){
      const i=y*stride+x,a=x>=4?rgba[i-4]:0,b=y?rgba[i-stride]:0,c=y&&x>=4?rgba[i-stride-4]:0;
      const p=a+b-c,pa=Math.abs(p-a),pb=Math.abs(p-b),pc=Math.abs(p-c);
      const predicted=[0,a,b,Math.floor((a+b)/2),pa<=pb&&pa<=pc?a:pb<=pc?b:c][filter];
      rgba[i]=(raw[y*(stride+1)+1+x]+predicted)&255;
    }
  }
  return {width,height,rgba};
}
export function encodePNG({width,height,rgba}){
  assert.equal(rgba.length,width*height*4);const head=Buffer.alloc(13);head.writeUInt32BE(width);head.writeUInt32BE(height,4);head[8]=8;head[9]=6;
  const rows=Buffer.alloc((width*4+1)*height);
  for(let y=0;y<height;y++)rgba.copy(rows,y*(width*4+1)+1,y*width*4,(y+1)*width*4);
  const chunk=(type,data)=>{const b=Buffer.alloc(data.length+12);b.writeUInt32BE(data.length);b.write(type,4);data.copy(b,8);b.writeUInt32BE(crc32(b.subarray(4,-4)),b.length-4);return b;};
  return Buffer.concat([signature,chunk('IHDR',head),chunk('IDAT',deflateSync(rows,{level:9})),chunk('IEND',Buffer.alloc(0))]);
}
export function upscale(image,scale){
  assert(Number.isInteger(scale)&&scale>0&&scale<=8);const width=image.width*scale,height=image.height*scale,rgba=Buffer.alloc(width*height*4);
  for(let y=0;y<height;y++)for(let x=0;x<width;x++){
    const src=(Math.floor(y/scale)*image.width+Math.floor(x/scale))*4;
    image.rgba.copy(rgba,(y*width+x)*4,src,src+4);
  }
  return {width,height,rgba};
}
