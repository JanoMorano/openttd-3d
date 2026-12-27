// GPL-2.0-only. Dated evidence for the catalog's approved appearances.
import {createHash,randomUUID} from 'node:crypto';
import {mkdir,readdir,readFile,stat,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {isApproved,listApprovals} from './catalog-approvals.mjs';
import {readReviewFile} from './assembly-review.mjs';

const missing=async promise=>{
  try{return await promise;}catch(error){if(error.code!=='ENOENT')throw error;return null;}
};
const json=async file=>JSON.parse(await readFile(file));
const digest=async (root,file)=>({file,sha256:createHash('sha256').update(await readFile(path.join(root,file))).digest('hex')});
const directory=(parent,id)=>path.join(parent,'catalog-history',id);

export async function catalogEvidence(input,batch,id){
  const [catalog,index]=await Promise.all([json(path.join(input,'catalog.json')),missing(json(path.join(batch,'index.json')))]);
  const row=catalog.rows.find(row=>row.id===id);
  if(!row)return null;
  const proposal=index?.rows.find(row=>row.id===id);
  const finished=[],parent=path.dirname(input);
  if(proposal?.status==='authored'){
    const names=await readdir(path.join(batch,id),{withFileTypes:true});
    const appearances=['',...names.filter(f=>f.isDirectory()&&/^appearance-\d+$/.test(f.name)).map(f=>f.name)];
    for(const appearance of appearances){
      const base=path.join(id,appearance),manifest=path.join(base,'manifest.json');
      const m=await json(path.join(batch,manifest)),variant=m.native.length-1,phase=m.phases.at(-1);
      const native=m.native[variant],shown=m.phases.length===5&&native.source_sprite===0?phase.file:native.file;
      finished.push({appearance:appearance||'appearance-0',variant,
        source_sprites:m.sources,steps:m.phases.map(({name,reference,description,referenceNote})=>({name,reference,description,referenceNote})),
        assumptions:m.assumptions,trace:m.trace,acceptance:m.acceptance,
        default_preview:path.join(base,shown),
        files:await Promise.all([...new Set([manifest,...[native.file,shown,m.atlas.file].map(file=>path.join(base,file))])].map(file=>digest(batch,file)))});
    }
  }else if(proposal){
    const entry=await json(path.join(batch,proposal.file));
    for(const [variant,m] of entry.variants.entries()){
      const model=await json(path.join(batch,m.file));
      finished.push({variant,source_sprites:m.patches,method:m.method??entry.method??entry.description??entry.scope,trace:model.trace,
        native_sprites:entry.native_sprites,
        files:await Promise.all([proposal.file,m.file,m.texture_file].filter(Boolean).map(file=>digest(batch,file)))});
    }
  }
  const variants=[...new Set(finished.map(v=>v.variant))];
  const assemblies=(await Promise.all(variants.map(variant=>readReviewFile(path.join(parent,'assembly-reviews'),id,variant))))
    .map(record=>record.variants.find(v=>v.id===record.active)).filter(Boolean);
  return {object:id,name:row.name,approved:await isApproved(parent,id),
    proposal:{batch:path.basename(batch),status:proposal?.status??row.status??'unavailable',finished},assemblies,
    source_sprites:(row.sprites??[]).map(({id,origin,file,offset})=>({id,origin,file,offset}))};
}

export async function approvalHistory(parent,id){
  const root=directory(parent,id),files=await missing(readdir(root))??[];
  const records=await Promise.all(files.filter(name=>name.endsWith('.json')).map(file=>json(path.join(root,file))));
  return records.sort((a,b)=>a.observed_at.localeCompare(b.observed_at));
}

export async function recordCatalogEvidence(input,batch,id,kind,selection){
  const snapshot=await catalogEvidence(input,batch,id);
  if(!snapshot)throw Error('Missing object '+id);
  const observed_at=new Date().toISOString(),root=directory(path.dirname(input),id);
  const selected=selection&&snapshot.proposal.finished.find(({appearance='appearance-0',variant})=>
    appearance==='appearance-'+selection.appearance&&variant===selection.variant);
  const selected_preview=selected?{appearance:selection.appearance,variant:selection.variant}:undefined;
  await mkdir(root,{recursive:true});
  await writeFile(path.join(root,observed_at.replaceAll(':','-')+'-'+randomUUID()+'.json'),
    JSON.stringify({kind,observed_at,...snapshot,selected_preview,approved:kind==='approval'||snapshot.approved},null,2)+'\n',{flag:'wx'});
}

export async function backfillApprovalHistory(input,batch){
  const parent=path.dirname(input),ids=await listApprovals(parent);
  let added=0;
  for(const id of ids){
    const previous=await approvalHistory(parent,id);
    if(previous.some(record=>record.kind!=='proposal'))continue;
    const marker=await stat(path.join(parent,'catalog-approvals',id+'.approved'));
    const snapshot=await catalogEvidence(input,batch,id),root=directory(parent,id);
    await mkdir(root,{recursive:true});
    await writeFile(path.join(root,'baseline.json'),JSON.stringify({kind:'retrospective',
      observed_at:new Date().toISOString(),approval_marker_mtime:marker.mtime.toISOString(),
      limitation:'Current locked proposal and available source evidence. The export or browser-local settings at the historical approval time may differ.',
      ...snapshot},null,2)+'\n',{flag:'wx'});
    added++;
  }
  return {approved:ids.length,added};
}
