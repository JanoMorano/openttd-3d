import {access,mkdir,readdir,unlink,writeFile} from 'node:fs/promises';
import path from 'node:path';

const directory=parent=>path.join(parent,'catalog-approvals');
const marker=(parent,id)=>{
  if(!/^[a-zA-Z0-9_-]+$/.test(id))throw Error('Neplatné ID objektu.');
  return path.join(directory(parent),id+'.approved');
};

export async function listApprovals(parent){
  try{
    const files=await readdir(directory(parent),{withFileTypes:true});
    return files.filter(f=>f.isFile()&&/^[a-zA-Z0-9_-]+\.approved$/.test(f.name))
      .map(f=>f.name.slice(0,-'.approved'.length)).sort();
  }catch(e){if(e.code==='ENOENT')return [];throw e;}
}

export async function isApproved(parent,id){
  try{await access(marker(parent,id));return true;}
  catch(e){if(e.code==='ENOENT')return false;throw e;}
}

export async function saveApproval(parent,id,approved){
  if(typeof approved!=='boolean')throw Error('Schválení musí být zaškrtnuté nebo odškrtnuté.');
  const file=marker(parent,id);
  if(approved){
    await mkdir(directory(parent),{recursive:true});
    try{await writeFile(file,'',{flag:'wx'});}catch(e){if(e.code!=='EEXIST')throw e;}
  }else{
    try{await unlink(file);}catch(e){if(e.code!=='ENOENT')throw e;}
  }
}

export async function assertCatalogEditable(parent,ids){
  const locked=(await listApprovals(parent)).filter(id=>!ids||ids.has(id));
  if(locked.length)throw Error('Schválené objekty jsou uzamčené: '+locked.join(', '));
}
