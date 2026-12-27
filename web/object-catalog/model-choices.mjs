// GPL-2.0-only. Which model the user prefers for an object, and what to change on it. Separate from approvals.
import {mkdir,readdir,readFile,rename,writeFile} from 'node:fs/promises';
import path from 'node:path';

const directory=parent=>path.join(parent,'model-choices');
const file=(parent,id)=>{
  if(!/^[a-zA-Z0-9_-]+$/.test(id))throw Error('Neplatné ID objektu.');
  return path.join(directory(parent),id+'.json');
};

async function readChoice(parent,id){
  try{return JSON.parse(await readFile(file(parent,id),'utf8'));}
  catch(e){if(e.code==='ENOENT')return {object:id,appearances:{}};throw e;}
}

export async function listChoices(parent){
  let files;
  try{files=await readdir(directory(parent));}catch(e){if(e.code==='ENOENT')return {};throw e;}
  const ids=files.filter(name=>/^[a-zA-Z0-9_-]+\.json$/.test(name)).map(name=>name.slice(0,-5)).sort();
  return Object.fromEntries(await Promise.all(ids.map(async id=>[id,(await readChoice(parent,id)).appearances])));
}

/** Checks a change of one appearance; only the fields it names are written. */
export function parseChoice(body){
  const {appearance,model,note}=body??{};
  if(!Number.isInteger(appearance)||appearance<0||appearance>3)throw Error('Neplatné provedení.');
  if(model===undefined&&note===undefined)throw Error('Chybí výběr i poznámka.');
  if(model!==undefined&&![null,'new','blender'].includes(model))throw Error('Neplatný výběr modelu.');
  if(note!==undefined&&(typeof note!=='string'||note.length>4000))throw Error('Neplatná poznámka.');
  return {appearance,...(model===undefined?{}:{model}),...(note===undefined?{}:{note:note.trim()})};
}

export async function saveChoice(parent,id,{appearance,...change}){
  const target=file(parent,id),record=await readChoice(parent,id);
  const saved={model:null,note:'',...record.appearances[appearance],...change,updated:new Date().toISOString()};
  record.appearances[appearance]=saved;
  await mkdir(directory(parent),{recursive:true});
  await writeFile(target+'.tmp',JSON.stringify(record,null,2)+'\n');
  await rename(target+'.tmp',target);
  return saved;
}
