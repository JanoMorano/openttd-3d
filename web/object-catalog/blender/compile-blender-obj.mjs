// GPL-2.0-only. node compile-blender-obj.mjs <shape.obj> <outdir> [sprite] [ground] [anchor=x,z]
// The OBJ is in tile coordinates; anchor is the catalog anchor (OpenTTD
// bounding-box origin dx,dy as [dy,dx]), so the building sprite lands where
// the game draws it.
// Projects the native sprite onto a shape modelled in Blender, renders four
// yaws and measures the 0° view against the native drawing.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {objToParts,shiftParts,anchorScreen,anchorArg} from './obj-format.mjs';
import {traceMapObject} from '../sprite-trace-export.mjs';
import {decodePNG,encodePNG} from '../png-rgba.mjs';
import {render,enlarge,strip} from '../iso-render.mjs';

const root=fileURLToPath(new URL('../../../',import.meta.url));
const {anchor,rest:args}=anchorArg(process.argv.slice(2));
// key=<catalog id>: take sprites from that catalog row (climates share sprite numbers).
const keyArg=args.find(a=>a.startsWith('key=')),rest=args.filter(a=>a!==keyArg);
const [objFile,out,spriteArg='2013',groundArg='2022']=rest;
const sprite=+spriteArg,ground=+groundArg;
const active=JSON.parse(readFileSync(path.join(root,'models/v2/OBJECT-CATALOG-20261101/active-proposals.json')));
const records=new Map(JSON.parse(readFileSync(path.join(active.input,'sprites.json'))).filter(s=>s.climate===0).map(s=>[s.id,s]));
const own=new Map();
if(keyArg){const row=JSON.parse(readFileSync(path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10/catalog.json'))).rows.find(r=>r.id===keyArg.slice(4));
  for(const m of row.sprites)own.set(m.id,path.join(root,'models/v2/OBJECT-CATALOG-20261101/all-export-10',m.file)),records.set(m.id,m);}
const load=id=>{const meta=records.get(id);return {...decodePNG(readFileSync(own.get(id)??path.join(active.input,meta.file))),meta,id};};
const parts=shiftParts(objToParts(readFileSync(objFile,'utf8')),anchor);
const recipe={sprite,ground,anchor,uvDensity:6,samplePixelCells:true,holes:'ground',preciseGround:true,read:()=>({}),parts:()=>parts};
const {model,atlas}=traceMapObject(recipe,load,'atlas.png');
mkdirSync(out,{recursive:true});
writeFileSync(path.join(out,'mesh.json'),JSON.stringify(model)+'\n');
writeFileSync(path.join(out,'atlas.png'),encodePNG(atlas));

// The native picture: ground at the tile corner, building moved by the anchor.
const frame={left:-48,top:-64,width:112,height:110};
const native={...frame,rgba:Buffer.alloc(frame.width*frame.height*4)};
for(const id of [ground,sprite]){
  const s=load(id),[ax,ay]=id===sprite?anchorScreen(anchor):[0,0];
  for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){
    const i=(y*s.width+x)*4,fx=x+s.meta.offset[0]+ax-frame.left,fy=y+s.meta.offset[1]+ay-frame.top;
    if(s.rgba[i+3]>=250&&fx>=0&&fy>=0&&fx<frame.width&&fy<frame.height)s.rgba.copy(native.rgba,(fy*frame.width+fx)*4,i,i+4);
  }
}
const views=[0,1,2,3].map(a=>render(model,atlas,frame,{azimuth:a,sy:32}));
let both=0,same=0,onlyNative=0,onlyModel=0;
for(let p=0;p<frame.width*frame.height;p++){
  const n=native.rgba[p*4+3],m=views[0].rgba[p*4+3];
  if(n&&m){both++;if(native.rgba.readUInt32BE(p*4)===views[0].rgba.readUInt32BE(p*4))same++;}
  else if(n)onlyNative++;else if(m)onlyModel++;
}
const triangles=model.parts.reduce((n,p)=>n+p.indices.length/3,0);
const report={obj:path.relative(root,objFile),anchor,parts:parts.map(p=>[p.name,p.faces.length]),triangles,
  silhouette_iou:+(both/(both+onlyNative+onlyModel)).toFixed(4),exact_rgba_in_overlap:+(same/both).toFixed(4),
  only_native:onlyNative,only_model:onlyModel};
writeFileSync(path.join(out,'report.json'),JSON.stringify(report,null,1)+'\n');
writeFileSync(path.join(out,'views.png'),encodePNG(enlarge(strip([native,...views],6),4)));
console.log(JSON.stringify(report));

// Mismatch map at 0°: red only in the native drawing, blue only in the model,
// yellow both but a different colour, grey matching.
const diff={...frame,rgba:Buffer.alloc(frame.width*frame.height*4)};
for(let p=0;p<frame.width*frame.height;p++){
  const n=native.rgba[p*4+3],m=views[0].rgba[p*4+3],o=p*4;
  const c=n&&m?(native.rgba.readUInt32BE(o)===views[0].rgba.readUInt32BE(o)?[170,170,170]:[240,200,0]):n?[220,0,0]:m?[0,80,255]:null;
  if(c){diff.rgba.set(c,o);diff.rgba[o+3]=255;}
}
writeFileSync(path.join(out,'mismatch.png'),encodePNG(enlarge(strip([native,diff],6),6)));
