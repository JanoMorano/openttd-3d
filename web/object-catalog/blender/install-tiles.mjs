// GPL-2.0-only. Build shape files in Blender and register them for the catalog.
// `native` {sprite,ground} is for a yard whose own ground drawing is the thing to model.
// A construction stage is a job {tile,shape,stage:{sprite,ground,origin,also,at,label}} (at:
// the frame to replace when the recipe never named the sprite, with a new label); it
// goes to models/industry-tile-<N>-s<sprite>.{json,obj} and models/stages.json.
//   node install-tiles.mjs <jobs.json>   [{tile,shape,description,also?:[tile],poses?:[sprite],empty?:true}]
// Writes models/industry-tile-<N>.{json,obj} and updates models/tiles.json; the
// .blend files go to models/v2/INDUSTRY-SHAPES-20261224/blend/.
import {readFileSync,writeFileSync,mkdirSync,existsSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {expanded,expand,patchPixels} from './shape.mjs';
import {objToParts} from './obj-format.mjs';
import {rowSprite} from './fit-shape.mjs';
import {stages} from './tile.mjs';
const here=fileURLToPath(new URL('.',import.meta.url)),root=path.resolve(here,'../../..'),work=path.join(root,'models/v2/INDUSTRY-SHAPES-20261224');
const jobs=JSON.parse(readFileSync(process.argv[2])),listFile=here+'models/tiles.json';
const list=existsSync(listFile)?JSON.parse(readFileSync(listFile)):[];
mkdirSync(work+'/blend',{recursive:true});
for(const j of jobs)if(j.empty){const s=stages(j.tile)[3],at=list.findIndex(e=>e.tile===j.tile),entry={tile:j.tile,empty:true,ground:s.ground,description:j.description};if(at<0)list.push(entry);else list[at]=entry;}
const stageFile=here+'models/stages.json',stageList=existsSync(stageFile)?JSON.parse(readFileSync(stageFile)):[];
const run=jobs.filter(j=>!j.empty).map(j=>{
  const shape=JSON.parse(readFileSync(j.shape)),s=j.stage??{...stages(j.tile)[3],...j.native},sprite=rowSprite('industry-tile-'+j.tile,s.sprite),name=`industry-tile-${j.tile}${j.stage?'-s'+s.sprite:''}`;
  for(const p of shape.parts)for(const patch of [p.rear,p.fill].filter(Boolean))for(const [x,y] of patchPixels(patch)){
    if(x>=sprite.width||y>=sprite.height||sprite.rgba[(y*sprite.width+x)*4+3]!==255)throw Error(`${name} ${p.name}: patch is not opaque at ${x},${y}`);}
  const parts=`${work}/blend/${name}-expanded.json`;writeFileSync(parts,JSON.stringify(expanded(shape)));
  writeFileSync(`${here}models/${name}.json`,'{"parts":[\n '+shape.parts.map(p=>JSON.stringify(p)).join(',\n ')+'\n]}\n');
  if(j.stage){
    const entry={tile:j.tile,also:[...new Set(s.also)].filter(t=>t!==j.tile),sprite:s.sprite,ground:s.ground,origin:s.origin,...(s.at?{at:s.at,label:s.label}:{})},at=stageList.findIndex(e=>e.sprite===s.sprite&&e.tile===j.tile);
    if(at<0)stageList.push(entry);else stageList[at]=entry;
  }else{
    const entry={tile:j.tile,...(j.also?{also:j.also}:{}),...(j.poses?{poses:j.poses}:{}),sprite:s.sprite,ground:s.ground,origin:s.origin,description:j.description},at=list.findIndex(e=>e.tile===j.tile);
    if(at<0)list.push(entry);else list[at]=entry;
  }
  return {parts,blend:`${work}/blend/${name}.blend`,obj:`${here}models/${name}.obj`,shape,tile:j.tile};
});
writeFileSync(work+'/jobs-blender.json',JSON.stringify(run.map(({parts,blend,obj})=>({parts,blend,obj}))));
const log=execFileSync('/Applications/Blender.app/Contents/MacOS/Blender',['-b',root+'/models/v2/INDUSTRY-FACTORY-20261224/t39/empty.blend','--python-exit-code','1','--python',here+'build_tiles.py','--',work+'/jobs-blender.json'],{encoding:'utf8',maxBuffer:1e8});
writeFileSync(work+'/blender.log',log);
for(const r of run){
  // Blender must hand back exactly the shape that was measured.
  const want=new Map(),got=new Map(objToParts(readFileSync(r.obj,'utf8')).map(p=>[p.name,p.faces.flat()]));
  for(const p of expand(r.shape))want.set(p.name,[...(want.get(p.name)??[]),...p.faces.flat()]);
  for(const [name,v] of want){const g=got.get(name);if(!g)throw Error(`tile ${r.tile}: Blender lost ${name}`);
    for(const f of [Math.min,Math.max])for(let k=0;k<3;k++)if(Math.abs(v.reduce((m,p)=>f(m,p[k]),v[0][k])-g.reduce((m,p)=>f(m,p[k]),g[0][k]))>1e-3)throw Error(`tile ${r.tile}: ${name} changed in Blender`);}
}
writeFileSync(listFile,'[\n '+list.sort((a,b)=>a.tile-b.tile).map(e=>JSON.stringify(e)).join(',\n ')+'\n]\n');
if(stageList.length)writeFileSync(stageFile,'[\n '+stageList.sort((a,b)=>a.tile-b.tile||a.sprite-b.sprite).map(e=>JSON.stringify(e)).join(',\n ')+'\n]\n');
console.log('installed',run.map(r=>r.tile).join(' '));
