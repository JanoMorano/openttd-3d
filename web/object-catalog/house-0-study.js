import {createRenderer} from './renderer.js';
import {constructionPhases,drawTileReference,houseAppearanceSlots,houseSourceGroups,houseTileReferences,loadConstructionPreview} from './catalog-preview.js';
import {wavefrontOBJ} from './wavefront.mjs';
const $=s=>document.querySelector(s),dynamic=document.documentElement.hasAttribute('data-house-study');
const query=new URLSearchParams(location.search),id=dynamic?query.get('id'):null;
const alternate=dynamic&&/^[123]$/.test(query.get('appearance'))?Number(query.get('appearance')):0;
const base=dynamic?`/proposal-data/${id}/${alternate?'appearance-'+alternate+'/':''}`:document.documentElement.dataset.studyBase||'/study-data/';
const el=(tag,text,className)=>{const e=document.createElement(tag);if(text)e.textContent=text;if(className)e.className=className;return e;};
const json=async file=>{const r=await fetch(base+file);if(!r.ok)throw new Error(file+': HTTP '+r.status+'. Spusť compile-proposals.mjs podle README.');return r.json();};
const dialog=$('dialog');$('.close').onclick=()=>dialog.close();
function enlarge(element){const copy=element.cloneNode(true);if(element instanceof HTMLCanvasElement)copy.getContext('2d').drawImage(element,0,0);$('#enlarged').replaceChildren(copy);dialog.showModal();}
async function showTileReferences(manifest){
  if(!(manifest.tiles??manifest.trace?.tiles)?.length)return;
  const response=await fetch('/data/catalog.json');
  if(!response.ok)return;
  const row=(await response.json()).rows.find(row=>row.id===manifest.object);
  if(!row)return;
  for(const reference of houseTileReferences(manifest,row.sprites)){
    const {canvas,caption}=await drawTileReference(reference);
    const figure=el('figure'),box=el('div',null,'sprite-box');
    box.append(canvas);figure.append(box,el('figcaption',caption));
    $('#references').append(figure);
  }
}
async function start(){
  if(dynamic&&!/^house-\d+$/.test(id??''))throw Error('Zadej identifikátor domu, například house-46.');
  const approval=fetch('/catalog-approvals.json').then(r=>r.ok?r.json():null).catch(()=>null);
  const manifest=await json('manifest.json'),texture=new Image();texture.src=base+manifest.atlas.file;await texture.decode();
  if(dynamic){
    const title=`House-${id.slice(6)}`+(alternate?' · provedení '+'ABCD'[houseAppearanceSlots(id).indexOf(alternate)]:'');
    $('#house-title').textContent=title;
    document.title=`${title} · OpenTTD 3D`;
    $('#house-assembly').href=`/assembly-editor.html?id=${id}`;
    $('#house-assembly').parentElement.hidden=!!alternate;
    $('#material-download').href=base+id+'.mtl';
    $('#atlas-download').href=base+manifest.atlas.file;
    $('#manifest-download').href=base+'manifest.json';
  }
  const nextLink=$('#next-house');
  if(nextLink){
    const response=await fetch('/proposal-data/index.json');
    if(response.ok){
      const nextId=`house-${Number(manifest.object.slice(6))+1}`;
      const next=(await response.json()).rows.find(row=>row.id===nextId&&row.status==='authored');
      if(next){nextLink.href=next.href;nextLink.hidden=false;}
    }
  }
  if(manifest.trace){
    const details=$('.study-provenance p:not(#source-proof)');
    if(details)details.textContent='Viditelné plochy nesou pixely ze své části původního spritu. Skryté plochy si texturu půjčují z protější strany. Zvětšení 8× zachovává zdrojové pixely.';
  }
  const models=new Map();for(const file of new Set([...manifest.phases,...manifest.native].map(p=>p.file)))models.set(file,await json(file));
  const construction=constructionPhases(manifest),adjusted=new Map();
  if(construction){
    const presentation={base,construction,traced:!!manifest.trace};
    const readModel=async url=>models.get(url.slice(base.length));
    for(const step of [1,2]){
      const preview=await loadConstructionPreview(presentation,step,readModel,async()=>texture);
      if(preview.construction_derived)adjusted.set(construction[step].file,preview);
    }
  }
  const references=manifest.reference_sprites||[{id:1421,title:'Základy'},{id:1422,title:'Skelet'},{id:1423,title:'Hotové provedení A'},{id:1425,title:'Hotové provedení B · ne další fáze'}];
  await showTileReferences(manifest).catch(error=>console.warn('Sestavená předloha se nepodařila načíst.',error));
  for(const {id,title,climate=0} of alternate?references:houseSourceGroups(manifest.object,references)[0]){
    const image=new Image();image.src='/data/sprites/'+climate+'/'+id+'.png';image.alt='OpenGFX '+id+' · '+title;
    const figure=el('figure'),box=el('div',null,'sprite-box');box.append(image);figure.append(box,el('figcaption','#'+id+' · '+title));$('#references').append(figure);
  }
  const approved=(await approval)?.approved.includes(manifest.object);
  $('.phase-detail .badge').textContent=approved===undefined?'Stav schválení nedostupný':approved?'Hotový vzhled schválený':'Čeká na hodnocení';
  const draw=createRenderer(),previewExports=new Map();let entries,index=0;
  const derivedPhase=phase=>$('#sequence').value==='proposal'?adjusted.get(phase.file):undefined;
  const phaseName=(phase,i)=>derivedPhase(phase)?i===1?'První konstrukce':'Rozestavěno':phase.name;
  function render(phase,yaw,canvas){
    const model=derivedPhase(phase)||models.get(phase.file);
    draw({...model,texture},yaw,canvas,{geometryOnly:!$('#show-texture').checked});
  }
  function select(i){
    index=i;const phase=entries[i];document.querySelectorAll('.phase-card').forEach((b,k)=>b.setAttribute('aria-pressed',String(k===i)));
    const derived=derivedPhase(phase);
    $('#phase-number').textContent=($('#sequence').value==='native'?'NATIVNÍ STAV':'NÁVRHOVÁ FÁZE')+' '+i+' / '+(entries.length-1);$('#phase-name').textContent=phaseName(phase,i);
    const sourceNote=phase.tile_sprites?.map(tile=>`House-${tile.house}: sprite ${tile.source_sprite}, podklad ${tile.ground_sprite}`).join(' · ');
    $('#phase-description').textContent=derived?.construction_note||phase.description||`${sourceNote||`Původní sprite ${phase.source_sprite}. Podklad ${phase.ground_sprite}`}. Pořadí podle src/table/town_land.h.`;
    const trace=phase.traced?manifest.trace:phase.traced_state;
    const pending=trace?.acceptance==='BELOW_0.95'||(phase.traced&&trace?.silhouette_iou_snapped<.95);
    $('#phase-reference').textContent=derived||approved&&i===entries.length-1?'':pending
      ?`Shoda obrysu${trace.silhouette_excludes_ground?' nad pozemkem':''} ${(100*trace.silhouette_iou_snapped).toLocaleString('cs-CZ')} %. Tento stav čeká na dopracování.`
      :phase.referenceNote||'Původní pořadí stavů. Prostorové provedení čeká na vizuální hodnocení.';
    const download=$('#mesh-download');
    if(derived){
      if(!previewExports.has(phase.file)){
        const obj=wavefrontOBJ(derived,manifest.object,'Catalog construction preview (OpenGFX 8.0, GPL-2.0-only)');
        previewExports.set(phase.file,URL.createObjectURL(new Blob([obj],{type:'text/plain'})));
      }
      download.href=previewExports.get(phase.file);
      download.download=phase.file.replace('.json','-preview.obj');
    }else{
      download.href=base+phase.file.replace('.json','.obj');
      download.download='';
    }
    $('#study-views').replaceChildren();
    for(const yaw of [0,90,180,270]){const button=el('button',null,'view-button');button.setAttribute('aria-label','Zvětšit fázi '+i+', pohled '+yaw);const canvas=el('canvas');canvas.width=480;canvas.height=360;render(phase,yaw,canvas);button.append(canvas,el('span',yaw+'°'));button.onclick=()=>enlarge(canvas);$('#study-views').append(button);}
  }
  function overview(){
    entries=$('#sequence').value==='native'?manifest.native:manifest.phases;$('#phases').replaceChildren();$('#phases').style.setProperty('--phase-count',entries.length);
    for(const [i,phase] of entries.entries()){
      const name=phaseName(phase,i),button=el('button',null,'phase-card');button.setAttribute('aria-label','Zobrazit fázi '+i+': '+name);const canvas=el('canvas');canvas.width=480;canvas.height=360;render(phase,0,canvas);button.append(canvas,el('span',($('#sequence').value==='native'?'STAV':'FÁZE')+' '+i,'step'),el('strong',name));button.onclick=()=>select(i);$('#phases').append(button);
    }select(Math.min(index,entries.length-1));
    $('#study-status').textContent=$('#show-texture').checked?'Atlas je načtený a UV textura aktivní. Vypnutím textury zobrazíš osvětlenou geometrii.':'UV textura je vypnutá. Osvětlení zvýrazňuje tvar a hrany geometrie.';
  }
  $('#sequence').onchange=()=>{index=0;overview();};$('#show-texture').onchange=overview;
  index=manifest.native.length-1;overview();
  const source=manifest.sources.find(s=>s.source_sprite===(manifest.primary_sprite||1423));
  $('#source-proof').textContent=manifest.version+' · GPL v2 · atlas '+manifest.atlas.width+'×'+manifest.atlas.height+' · nejbližší soused 8× · sprite '+source.source_sprite+' SHA-256 '+source.sha256+'. Model má UV souřadnice, původ textur je v manifestu.';
  $('#atlas-image').src=texture.src;
}
start().catch(error=>{$('#study-status').textContent='Návrh se nepodařilo načíst: '+error.message;});
