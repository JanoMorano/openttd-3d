// GPL-2.0-only. Build scene shapes (see scene.mjs) in Blender and register them.
//   node install-scenes.mjs <jobs.json>   (a stage may be [stage,step] for moving equipment)
// jobs: [{id,shape,description,stages:[3,0,1],cut?:true,poses?:{"industry-tile-88":{tile:79,sprite:2263,swap:[2263,2264,2265]}}}]
// Writes models/scene-<id>.{json,obj} and updates models/scenes.json.
import {readFileSync,writeFileSync,mkdirSync,existsSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {objToParts} from './obj-format.mjs';
import {rowSprite} from './fit-shape.mjs';
import {patchPixels} from './shape.mjs';
import {sceneTiles,sceneLayers,sceneMeshes} from './scene.mjs';
const here=fileURLToPath(new URL('.',import.meta.url)),root=path.resolve(here,'../../..'),work=path.join(root,'models/v2/INDUSTRY-SHAPES-20261224');
const listFile=here+'models/scenes.json',list=existsSync(listFile)?JSON.parse(readFileSync(listFile)):[];
mkdirSync(work+'/blend',{recursive:true});
/** Opacity of the picture that a source of this scene projects. */
function drawing(id,layers){
  const at=layers.map(([n,x,z])=>{const s=rowSprite(id,n);return {s,l:s.meta.offset[0]+2*(x-z),t:s.meta.offset[1]+x+z};}),l=Math.min(...at.map(a=>a.l)),t=Math.min(...at.map(a=>a.t));
  return (x,y)=>at.some(a=>{const u=x+l-a.l,v=y+t-a.t;return u>=0&&v>=0&&u<a.s.width&&v<a.s.height&&a.s.rgba[(v*a.s.width+u)*4+3]===255;});
}
const run=jobs().map(j=>{
  const shape=JSON.parse(readFileSync(j.shape)),tiles=sceneTiles(j.id),meshes=sceneMeshes(shape),bad=new Set();
  for(const frame of j.stages.filter(s=>s!==null)){
    const [stage,step]=[frame].flat(),layers=sceneLayers(tiles,stage,step),opaque=Object.fromEntries(Object.entries(layers).filter(([,l])=>l.length).map(([k,l])=>[k,drawing(j.id,l)]));
    for(const p of shape.parts)if((p.from??0)<=stage&&stage<=(p.until??3)&&(!p.steps||p.steps.includes(step)))for(const q of [p,...Object.values(p.kinds??{})])for(const patch of [q.rear,q.fill].filter(Boolean))
      for(const [px,py] of patchPixels(patch))if(!opaque[p.source??'all']?.(px,py))bad.add(`${j.id} stage ${stage} ${q.name}: patch ${patch} is not opaque`);
  }
  if(bad.size)throw Error([...bad].join('\n'));
  const name='scene-'+j.id,parts=`${work}/blend/${name}-expanded.json`;
  writeFileSync(parts,JSON.stringify({parts:[...meshes].map(([name,faces])=>({name,type:'mesh',faces}))}));
  writeFileSync(`${here}models/${name}.json`,'{"parts":[\n '+shape.parts.map(p=>JSON.stringify(p)).join(',\n ')+'\n]}\n');
  const {shape:_,...entry}=j,at=list.findIndex(e=>e.id===j.id);if(at<0)list.push(entry);else list[at]=entry;
  return {parts,blend:`${work}/blend/${name}.blend`,obj:`${here}models/${name}.obj`,meshes,id:j.id};
});
function jobs(){return JSON.parse(readFileSync(process.argv[2]));}
writeFileSync(work+'/scenes-blender.json',JSON.stringify(run.map(({parts,blend,obj})=>({parts,blend,obj}))));
writeFileSync(work+'/blender-scenes.log',execFileSync('/Applications/Blender.app/Contents/MacOS/Blender',['-b',root+'/models/v2/INDUSTRY-FACTORY-20261224/t39/empty.blend','--python-exit-code','1','--python',here+'build_tiles.py','--',work+'/scenes-blender.json'],{encoding:'utf8',maxBuffer:1e8}));
for(const r of run){
  // Blender must hand back exactly the faces that were measured.
  const got=new Map(objToParts(readFileSync(r.obj,'utf8')).map(p=>[p.name,p.faces]));
  for(const [name,faces] of r.meshes){const g=got.get(name);if(!g||g.length!==faces.length)throw Error(`${r.id}: Blender changed ${name} (${g?.length} of ${faces.length} faces)`);
    for(const f of [Math.min,Math.max])for(let k=0;k<3;k++){const e=F=>F.flat().reduce((m,v)=>f(m,v[k]),F[0][0][k]);if(Math.abs(e(faces)-e(g))>1e-3)throw Error(`${r.id}: ${name} moved in Blender`);}}
}
writeFileSync(listFile,'[\n '+list.map(e=>JSON.stringify(e)).join(',\n ')+'\n]\n');
console.log('installed',run.map(r=>r.id).join(' '));
