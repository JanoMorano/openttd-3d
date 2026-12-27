import {composeAssembly,defaultRecipe} from './assembly-model.js';
export async function describeObject(id,readJSON){
  const [catalog,index]=await Promise.all([readJSON('/data/catalog.json'),readJSON('/proposal-data/index.json')]),row=catalog.rows.find(r=>r.id===id),proposal=index.rows.find(r=>r.id===id);
  if(!row||!proposal)throw Error('Neznámý objekt '+id);
  if(proposal.status==='authored'){const base='/proposal-data/'+id+'/',manifest=await readJSON(base+'manifest.json');return {object:id,name:row.name,status:proposal.status,base,variants:manifest.native.map(s=>({file:s.file,label:s.name})),selected:manifest.native.length-1,sprites:row.sprites};}
  if(['authored-object','automatic-uv','needs-uv'].includes(proposal.status)){const entry=await readJSON('/proposal-data/'+proposal.file);return {object:id,name:row.name,status:proposal.status,base:'/proposal-data/',variants:entry.variants,selected:0,sprites:entry.sprites??row.sprites};}
  return {object:id,name:row.name,status:proposal.status,base:'/data/',variants:['absent','empty'].includes(proposal.status)?[]:row.variants,selected:0,sprites:row.sprites};
}
export async function loadObject(description,variant,readJSON,readImage){
  if(!description.variants[variant])throw Error('Tento objekt nemá vybranou prostorovou variantu.');
  const m=await readJSON(description.base+description.variants[variant].file);
  return {...m,source_key:description.object+':'+variant,texture:m.texture_file?await readImage(description.base+m.texture_file):null};
}
export function reviewURL(id,variant){return '/assembly-reviews/'+id+'/'+variant+'.json';}
export async function readReview(id,variant,readJSON){return readJSON(reviewURL(id,variant));}
export function activeRecipe(record){return record.variants.find(v=>v.id===record.active)?.recipe||null;}
export async function assembleObject(target,id,variant,recipe,readJSON,readImage){
  recipe=recipe||defaultRecipe(id,variant);const sources=new Map([[id+':'+variant,target]]);
  const entries=[...recipe.slots,...recipe.panels].filter(Boolean),unique=new Map(entries.map(e=>[e.object+':'+e.variant,e]));
  await Promise.all([...unique].map(async([key,e])=>{if(!sources.has(key))sources.set(key,await loadObject(await describeObject(e.object,readJSON),e.variant,readJSON,readImage));}));
  return {model:composeAssembly(target,recipe,sources),sources};
}
export function bindAssemblyTextures(model,sources){
  const white=document.createElement('canvas');white.width=white.height=1;white.getContext('2d').fillStyle='#fff';white.getContext('2d').fillRect(0,0,1,1);
  const images=new Map([...sources].map(([key,m])=>[key,m.texture||white])),unique=[...new Set(images.values())];
  if(unique.length===1)return {...model,texture:unique[0]};
  const limit=8192,placements=new Map();let x=0,y=0,row=0,width=0;
  for(const image of [...unique].sort((a,b)=>b.height-a.height)){if(image.width>limit||image.height>limit)throw Error('Atlas je větší než prostor pro skládání.');if(x+image.width>limit){y+=row;x=0;row=0;}placements.set(image,[x,y]);x+=image.width;row=Math.max(row,image.height);width=Math.max(width,x);}
  const height=y+row;if(height>limit)throw Error('Příliš mnoho různých atlasů v jedné variantě. Použij méně zdrojových modelů.');
  const canvas=document.createElement('canvas');canvas.width=width;canvas.height=height;const ctx=canvas.getContext('2d');
  for(const [image,[x,y]] of placements)ctx.drawImage(image,x,y);
  const parts=model.parts.map(p=>{const image=images.get(p.source_key);if(!image)throw Error('Chybí atlas zdrojového dílu.');const [x,y]=placements.get(image);return {...p,uv0:p.uv0.map(([u,v])=>[(x+u*image.width)/width,(y+v*image.height)/height]),...(p.uv_rect?{uv_rect:p.uv_rect.map(([u,v,w,h])=>w>0?[(x+u*image.width)/width,(y+v*image.height)/height,w*image.width/width,h*image.height/height]:[0,0,0,0])}:{})};});
  return {...model,parts,texture:canvas};
}
