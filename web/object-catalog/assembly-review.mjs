import {readFile,writeFile,mkdir,rename} from 'node:fs/promises';
import {randomUUID} from 'node:crypto';
import path from 'node:path';
const objectID=/^[a-zA-Z0-9_-]+$/;
export function validateReview(record,object,variant){
  if(!objectID.test(object)||!Number.isInteger(variant)||variant<0||record.schema!==1||record.object!==object||record.variant!==variant||!Array.isArray(record.variants))throw Error('Neplatná identita uložené varianty.');
  const ids=new Set();
  for(const v of record.variants){
    if(typeof v.id!=='string'||!objectID.test(v.id)||ids.has(v.id)||typeof v.name!=='string'||!v.name.trim()||v.name.length>100)throw Error('Neplatný název nebo identita varianty.');ids.add(v.id);
    const r=v.recipe;if(!r||r.slots?.length!==8||r.panels?.length!==16||!Number.isFinite(r.depth)||r.depth<.02||r.depth>.25)throw Error('Varianta vyžaduje osm dílů a šestnáct panelů.');
    for(const [entries,count] of [[r.slots,8],[r.panels,16]])for(const e of entries)if(e&&(!objectID.test(e.object)||!Number.isInteger(e.variant)||e.variant<0||!Number.isInteger(e.piece)||e.piece<0||e.piece>=count||![0,90,180,270].includes(e.rotation)||typeof e.mirror!=='boolean'))throw Error('Neplatné přiřazení zdrojového dílu.');
  }
  if(record.active!==null&&!ids.has(record.active))throw Error('Aktivní varianta chybí.');return record;
}
export async function readReviewFile(root,object,variant){
  if(!objectID.test(object)||!Number.isInteger(variant)||variant<0)throw Error('Neplatný objekt.');
  try{return validateReview(JSON.parse(await readFile(path.join(root,object+'-'+variant+'.json'))),object,variant);}catch(e){if(e.code==='ENOENT')return {schema:1,object,variant,active:null,variants:[]};throw e;}
}
export async function saveReviewFile(root,object,variant,record){
  validateReview(record,object,variant);const history=path.join(root,'history');await mkdir(history,{recursive:true});
  const name=object+'-'+variant,stamp=Date.now()+'-'+randomUUID(),bytes=JSON.stringify(record,null,2)+'\n',temporary=path.join(root,name+'-'+stamp+'.pending');
  await writeFile(path.join(history,name+'-'+stamp+'.json'),bytes,{flag:'wx'});await writeFile(temporary,bytes,{flag:'wx'});await rename(temporary,path.join(root,name+'.json'));return record;
}
