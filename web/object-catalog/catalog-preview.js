// Select the authored study from catalog metadata; never replace it with the old mesh on failure.
import {applyChoice,readChoice} from './segment-model.js';
import {activeRecipe,readReview,assembleObject,bindAssemblyTextures} from './assembly-source.js';
import {clipModel,modelBounds} from './assembly-model.js';

// Unique building sprites in native stage order, one group per map appearance.
const houseAppearances={
  'house-0':[[1421,1422,1423],[1421,1422,1425]],
  'house-6':[[1444,1445,1446],[1502,1504,1506]],
  'house-24':[[1492],[1494],[1488],[1490]],
  'house-26':[[1500],[1571,1573,1575],[1508,1510,1512],[1514,1516,1518]],
  'house-27':[[1521,1523],[1525,1527,1529]],
  'house-28':[[1531,1533,1535],[1547,1549,1551]],
  'house-29':[[1537],[1539]],
  'house-37':[[1567],[1569]],
  'house-38':[[4571],[4573]],
  'house-56':[[4448,4449,4450],[4454,4455,4456]],
  'house-57':[[4448,4449,4450,4451],[4454,4455,4456,4457]],
  'house-81':[[4597],[4598],[4599],[4600]],
};

export function houseAppearanceSlots(object){
  const count=houseAppearances[object]?.length;
  return count===4?[0,1,2,3]:count===2?[0,object==='house-0'?1:2]:[0];
}

export function houseSourceGroups(object,sprites){
  const groups=houseAppearances[object];
  if(!groups)return [sprites];
  return groups.map(ids=>ids.flatMap(id=>sprites.filter(sprite=>sprite.id===id)));
}

export function constructionPhases(manifest){
  return manifest.phases?.length===5?manifest.phases.filter((_,i)=>i!==3):null;
}

export function houseTileReferences(manifest,sprites){
  const tiles=manifest.tiles??manifest.trace?.tiles;
  if(!tiles?.length)return [];
  const seen=new Set(),references=[];
  for(const state of manifest.native){
    const pieces=state.tile_sprites?.filter(piece=>piece.source_sprite);
    if(!pieces||pieces.length<2)continue;
    const key=pieces.map(piece=>`${piece.house}:${piece.source_sprite}`).join(',');
    if(seen.has(key))continue;
    const layers=pieces.map(piece=>{
      const tile=tiles.find(t=>t.id===piece.house),sprite=sprites.find(s=>s.id===piece.source_sprite);
      if(!tile||!sprite?.offset)return null;
      return {sprite,left:sprite.offset[0]+2*(tile.x-tile.z),top:sprite.offset[1]+tile.x+tile.z};
    });
    if(layers.some(layer=>!layer))continue;
    seen.add(key);
    const left=Math.min(...layers.map(layer=>layer.left)),top=Math.min(...layers.map(layer=>layer.top));
    const width=Math.max(...layers.map(layer=>layer.left+layer.sprite.width))-left;
    const height=Math.max(...layers.map(layer=>layer.top+layer.sprite.height))-top;
    references.push({state:state.state,width,height,layers:layers.map(layer=>({...layer,left:layer.left-left,top:layer.top-top}))});
  }
  return references;
}

export async function drawTileReference(reference){
  const sprites=await Promise.all(reference.layers.map(async ({sprite})=>{
    const image=new Image();image.src='/data/'+sprite.file;await image.decode();return image;
  }));
  const canvas=document.createElement('canvas');
  canvas.width=reference.width;canvas.height=reference.height;
  canvas.style.width=2*reference.width+'px';
  const ids=reference.layers.map(({sprite})=>'#'+sprite.id).join(' + ');
  canvas.setAttribute('role','img');canvas.setAttribute('aria-label',`Původní díly ${ids} složené do celku`);
  const context=canvas.getContext('2d');
  reference.layers.forEach(({left,top},i)=>context.drawImage(sprites[i],left,top));
  return {canvas,caption:`Celá předloha · stav ${reference.state} · ${ids}`};
}

export async function describePreview(row,proposal,readJSON,appearance=0){
  if(proposal?.status==='empty'&&row.status!=='empty')return {authored:false,object:row.id,base:'/data/',variants:[],selected:0};
  if(['authored-object','automatic-uv','needs-uv'].includes(proposal?.status)){const entry=await readJSON('/proposal-data/'+proposal.file);return {authored:false,proposal:true,object:row.id,base:'/proposal-data/',variants:entry.variants,selected:0,sprites:entry.sprites??row.sprites};}
  if(proposal?.status!=='authored')return {authored:false,object:row.id,base:'/data/',variants:row.variants,selected:0};
  const base='/proposal-data/'+row.id+'/'+(appearance?'appearance-'+appearance+'/':''),manifest=await readJSON(base+'manifest.json');
  if(manifest.object!==row.id||!manifest.native?.length||(manifest.appearance??0)!==appearance)throw Error('Chybí stavy nového modelu '+row.id);
  const selected=manifest.native.length-1;
  const construction=constructionPhases(manifest);
  return {authored:true,object:row.id,base,appearance,variants:manifest.native.map(s=>({file:s.file,label:s.name})),selected,construction,traced:!!manifest.trace,
    tileReferences:houseTileReferences(manifest,row.sprites??[]),
    sharedConstruction:construction&&manifest.native[selected].source_sprite===0};
}

export async function loadConstructionPreview(description,step,readJSON,readTexture){
  const phases=description.construction;
  const read=phase=>readJSON(description.base+phase.file);
  if(step===3&&!description.sharedConstruction)return loadPreview(description,description.selected,readJSON,readTexture);
  let model=await read(phases[step]),derived=false;
  if(step===1||step===2){
    const [start,base,upper,finished]=await Promise.all(phases.map(read));
    const bounds=modelBounds(finished),floor=modelBounds(start)[1][1];
    const height=m=>modelBounds(m)[1][1]-floor,total=bounds[1][1]-floor;
    const shape=m=>JSON.stringify(m.parts.map(p=>p.positions));
    const distinct=(model,...others)=>others.every(other=>shape(model)!==shape(other));
    const drawn=i=>!description.traced||phases[i].reference!==phases[3].reference;
    const useUpper=distinct(upper,start,finished)&&(drawn(2)||height(upper)>.32*total&&height(upper)<.995*total);
    const upperHeight=useUpper?height(upper):.68*total;
    const useBase=distinct(base,start,finished)&&(drawn(1)||height(base)>.02*total&&height(base)<.83*upperHeight)&&(!useUpper||distinct(base,upper));
    if(total>0&&!(step===1?useBase:useUpper)){
      bounds[1][1]=floor+total*(step===1?.23:.68);
      model={...clipModel(finished,bounds),preview_bounds:finished.preview_bounds};
      derived=true;
    }
  }
  return {...model,texture:await readTexture(description.base+model.texture_file),construction_derived:derived,
    construction_note:derived?'Doplněný mezikrok z geometrie a UV hotového modelu.':
      step===3?'Kompletní sdílená stavba. Samostatná herní dlaždice má vlastní původní stav.':phases[step].name};
}
export async function loadPreview(description,index,readJSON,readTexture){
  const model=await readJSON(description.base+description.variants[index].file);
  if(description.authored&&!model.texture_file)throw Error('Chybí textura nového modelu.');
  const textured={...model,source_key:description.object+':'+index,...(model.texture_file?{texture:await readTexture(description.base+model.texture_file)}:{})};
  if(description.appearance)return textured;
  const record=await readReview(description.object,index,readJSON),recipe=activeRecipe(record);
  const choice=description.authored?readChoice(description.object,index):null;
  if(!recipe&&model.style==='traced-from-sprite'&&choice&&choice.mode!=='original')
    return {...textured,variant_warning:'Uložená varianta patří předchozí geometrii. Je zachovaná; nyní se zobrazuje nový odečtený model.'};
  if(recipe){const result=await assembleObject(textured,description.object,index,recipe,readJSON,readTexture);return bindAssemblyTextures(result.model,result.sources);}
  return description.authored?applyChoice(textured,choice,index,readJSON,readTexture):textured;
}
