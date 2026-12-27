// GPL-2.0-only. node make-reference.mjs <outdir> <ground> <sprite> [left top width height] [anchor=x,z]
// Writes reference.png (native ground + building at their offsets) and
// reference.json (the screen frame) for the Blender camera background.
// The building moves by the catalog anchor like in compile-blender-obj.mjs.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {decodePNG,encodePNG} from '../png-rgba.mjs';
import {anchorScreen,anchorArg} from './obj-format.mjs';

const root=fileURLToPath(new URL('../../../',import.meta.url));
export function nativePicture(ids,frame,shifts=[],key){
  const own=new Map();
  if(key){const row=JSON.parse(readFileSync(path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10/catalog.json'))).rows.find(r=>r.id===key);
    for(const m of row.sprites)own.set(m.id,[m,path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10',m.file)]);}
  const active=JSON.parse(readFileSync(path.join(root,'models/v2/OBJECT-CATALOG-20261101/active-proposals.json')));
  const records=new Map(JSON.parse(readFileSync(path.join(active.input,'sprites.json'))).filter(s=>s.climate===0).map(s=>[s.id,s]));
  const image={...frame,rgba:Buffer.alloc(frame.width*frame.height*4)};
  for(const [n,id] of ids.entries()){
    const [ax,ay]=shifts[n]??[0,0];
    const [meta,file]=own.get(id)??[records.get(id),path.join(active.input,records.get(id).file)],s=decodePNG(readFileSync(file));
    for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){
      const i=(y*s.width+x)*4,fx=x+meta.offset[0]+ax-frame.left,fy=y+meta.offset[1]+ay-frame.top;
      if(s.rgba[i+3]>=250&&fx>=0&&fy>=0&&fx<frame.width&&fy<frame.height)s.rgba.copy(image.rgba,(fy*frame.width+fx)*4,i,i+4);
    }
  }
  return image;
}
if(process.argv[1]===fileURLToPath(import.meta.url)){
  const {anchor,rest:args}=anchorArg(process.argv.slice(2));
  const keyArg=args.find(a=>a.startsWith('key=')),rest=args.filter(a=>a!==keyArg);
  const [out,ground,sprite,left='-48',top='-64',width='112',height='110']=rest;
  const frame={left:+left,top:+top,width:+width,height:+height};
  mkdirSync(out,{recursive:true});
  const image=nativePicture([+ground,+sprite],frame,[[0,0],anchorScreen(anchor)],keyArg?.slice(4));
  writeFileSync(path.join(out,'reference.png'),encodePNG(image));
  writeFileSync(path.join(out,'reference.json'),JSON.stringify({...frame,ground:+ground,sprite:+sprite,anchor})+'\n');
}
