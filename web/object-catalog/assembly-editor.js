import {createRenderer} from './renderer.js';
import {defaultRecipe,modelBounds,cellBounds,panelBounds,clipModel} from './assembly-model.js';
import {describeObject,loadObject,readReview,reviewURL,activeRecipe,assembleObject,bindAssemblyTextures} from './assembly-source.js';
const $=s=>document.querySelector(s),cache=new Map(),draw=createRenderer();
const json=async url=>{if(!cache.has(url))cache.set(url,fetch(url).then(r=>{if(!r.ok)throw Error(url+': HTTP '+r.status);return r.json();}));return cache.get(url);};
const image=async url=>{if(!cache.has(url)){const i=new Image();i.src=url;cache.set(url,i.decode().then(()=>i));}return cache.get(url);};
const option=(value,text)=>{const o=document.createElement('option');o.value=value;o.textContent=text;return o;};
const sides=['1–2','2–3','3–4','4–1'],label=(kind,i)=>kind==='slots'?(i<4?'Dole ':'Nahoře ')+(i%4+1):sides[Math.floor(i/4)]+' · '+(i%4<2?'dole':'nahoře')+' · '+(i%2?'pravá':'levá');
let rows,description,target,recipe,record,selected=0,generation=0,controlGeneration=0,sourceDescription;
const kind=()=>$('#piece-kind').value,entry=()=>recipe[kind()][selected];
function begin(message){generation++;$('#assembly-status').textContent=message;$('#save-assembly').disabled=true;return generation;}
function buttons(){const k=kind();$('#piece-buttons').replaceChildren(...recipe[k].map((e,i)=>{const b=document.createElement('button');b.type='button';b.textContent=label(k,i);b.setAttribute('aria-label','Vybrat '+label(k,i));b.setAttribute('aria-pressed',String(i===selected));b.dataset.empty=String(!e);b.dataset.override=String(k==='panels'&&!!e);b.onclick=()=>{selected=i;controls().catch(fail);};return b;}));}
async function sourceVariants(variant){const id=$('#source-object').value,d=await describeObject(id,json);if(id!==$('#source-object').value)return;sourceDescription=d;$('#source-variant').replaceChildren(...sourceDescription.variants.map((v,i)=>option(i,v.label)));$('#source-variant').value=String(Math.min(variant||0,sourceDescription.variants.length-1));}
async function controls(){
 const token=++controlGeneration,k=kind(),index=selected,e=entry()||{object:description.object,variant:Number($('#target-variant').value),piece:selected,rotation:0,mirror:false};buttons();$('#piece-title').textContent=label(kind(),selected);$('#piece-enabled').checked=!!entry();$('#piece-enabled-label').lastChild.textContent=kind()==='slots'?' Použít tento díl':' Nahradit tento fasádní panel';$('#source-controls').hidden=!entry();$('#source-object').value=e.object;await sourceVariants(e.variant);if(token!==controlGeneration||k!==kind()||index!==selected||e.object!==$('#source-object').value)return;
 $('#source-piece').replaceChildren(...Array.from({length:kind()==='slots'?8:16},(_,i)=>option(i,label(kind(),i))));$('#source-piece').value=String(e.piece);$('#source-rotation').value=String(e.rotation);$('#source-mirror').checked=e.mirror;await piecePreview();
}
async function piecePreview(){
 const c=$('#piece-preview'),ctx=c.getContext('2d');ctx.fillStyle='#f0f2ec';ctx.fillRect(0,0,c.width,c.height);if(!entry()||!sourceDescription?.variants.length)return;
 const id=$('#source-object').value,variant=Number($('#source-variant').value),k=kind(),index=selected,piece=$('#source-piece').value,m=await loadObject(sourceDescription,variant,json,image);if(id!==$('#source-object').value||variant!==Number($('#source-variant').value)||k!==kind()||index!==selected||piece!==$('#source-piece').value)return;
 const bounds=modelBounds(m),region=kind()==='slots'?cellBounds(bounds,Number($('#source-piece').value)):panelBounds(bounds,Number($('#source-piece').value),recipe.depth),clipped=clipModel(m,region);if(!clipped.parts.some(p=>p.indices.length))return;draw(bindAssemblyTextures({...clipped,source_key:m.source_key,parts:clipped.parts.map(p=>({...p,source_key:m.source_key})),preview_bounds:region},new Map([[m.source_key,m]])),0,c);
}
async function preview(){
 const token=begin('Skládám geometrii a textury…'),state=Number($('#target-variant').value),result=await assembleObject(target,description.object,state,recipe,json,image);if(token!==generation)return;
 const m=bindAssemblyTextures(result.model,result.sources);$('#assembly-views').replaceChildren();
 if(!m.parts.some(p=>p.indices.length)){const p=document.createElement('p');p.textContent='Sestava je prázdná. Zapni některý objemový díl.';$('#assembly-views').append(p);}else for(const yaw of [0,90,180,270]){const f=document.createElement('figure'),c=document.createElement('canvas'),caption=document.createElement('figcaption');c.width=480;c.height=360;c.setAttribute('aria-label','Sestavený model '+yaw+'°');draw(m,yaw,c);caption.textContent=yaw+'°';f.append(c,caption);$('#assembly-views').append(f);}
 $('#cut-status').textContent=m.cut_surface_status==='open-triangle-cuts'?'Šikmé nebo nepravidelné výřezy mohou mít otevřené řezné plochy. Zkontroluj je ze všech stran.':'';
 $('#assembly-status').textContent='Náhled připravený. Změny se použijí v katalogu po uložení.';$('#save-assembly').disabled=false;
}
async function changeSource(){controlGeneration++;const token=begin('Načítám zdrojový díl…');await sourceVariants(0);if(token!==generation)return;return updateEntry();}
async function updateEntry(){
 if($('#piece-enabled').checked){if(!sourceDescription?.variants.length)throw Error('Zdrojový objekt nemá geometrii.');recipe[kind()][selected]={object:$('#source-object').value,variant:Number($('#source-variant').value),piece:Number($('#source-piece').value),rotation:Number($('#source-rotation').value),mirror:$('#source-mirror').checked};}else recipe[kind()][selected]=null;
 $('#source-controls').hidden=!entry();buttons();await preview();await piecePreview();
}
function savedOptions(){const value=$('#saved-variant').value;$('#saved-variant').replaceChildren(option('','Nová varianta'),...record.variants.map(v=>option(v.id,v.name)));$('#saved-variant').value=value;}
async function selectVariant(){
 const token=begin('Načítám variantu…'),state=Number($('#target-variant').value),m=await loadObject(description,state,json,image),r=await readReview(description.object,state,json);if(token!==generation)return;target=m;record=r;
 recipe=structuredClone(activeRecipe(record)||defaultRecipe(description.object,state));selected=0;$('#saved-variant').value='';savedOptions();$('#saved-variant').value=record.active||'';$('#variant-name').value=record.variants.find(v=>v.id===record.active)?.name||'Varianta 1';$('#skin-depth').value=String(Math.round(recipe.depth*100));$('#skin-value').textContent=$('#skin-depth').value+' %';$('#save-status').textContent=record.active?'Načtená projektová varianta.':'Změny náhledu se ukládají tlačítkem.';await controls();await preview();
}
async function selectObject(){
 const token=begin('Načítám objekt…'),id=$('#target-object').value,d=await describeObject(id,json);if(token!==generation)return;description=d;$('#object-title').textContent=id+' · '+description.name;$('#target-variant').replaceChildren(...description.variants.map((v,i)=>option(i,v.label)));$('#target-variant').value=String(description.selected);history.replaceState(null,'','?id='+id);
 const statuses={authored:'Autorský návrh · čeká na posouzení', 'automatic-uv':'Automatické textury · tvar původní geometrie',proxy:'Diagnostická náhrada · vlastní model chybí',absent:'Geometrie chybí',empty:'Záměrně prázdný nativní stav','needs-uv':'Přiřazení UV chybí'};$('#model-kind').textContent=statuses[description.status]||description.status;
 $('#assembly-originals').replaceChildren(...description.sprites.map(s=>{const i=new Image();i.src='/data/'+s.file;i.alt='Původní sprite '+s.id;i.loading='lazy';return i;}));
 $('.assembly-layout').hidden=!description.variants.length;if(!description.variants.length){$('#assembly-status').textContent='Tato položka zatím nemá prostorovou geometrii pro skládání. Podklady a stav jsou evidované v katalogu.';return;}await selectVariant();
}
async function save(){
 $('#save-assembly').disabled=true;const token=generation,object=description.object,state=Number($('#target-variant').value),next=structuredClone(record),name=$('#variant-name').value.trim();if(!name)throw Error('Zadej název varianty.');const id=$('#saved-variant').value||crypto.randomUUID(),v={id,name,recipe:structuredClone(recipe)},at=next.variants.findIndex(v=>v.id===id);if(at<0)next.variants.push(v);else next.variants[at]=v;next.active=id;
 const url=reviewURL(object,state),response=await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(next)});cache.delete(url);if(token!==generation||object!==description.object||state!==Number($('#target-variant').value))return;
 if(response.status===409){$('#save-status').textContent=(await response.json()).error;return;}
 if(!response.ok)throw Error('Uložení do projektu se nezdařilo. Náhled zůstává otevřený.');const saved=await response.json();if(token!==generation)return;record=saved;savedOptions();$('#saved-variant').value=id;$('#save-status').textContent='Uloženo do projektu včetně historie. Tato varianta se použije v hlavním katalogu po obnovení.';$('#save-assembly').disabled=false;
}
function fail(e){$('#assembly-status').textContent=e.message;$('#save-assembly').disabled=true;}
async function start(){
 const catalog=await json('/data/catalog.json');rows=catalog.rows;for(const select of [$('#target-object'),$('#source-object')])select.replaceChildren(...rows.map(r=>option(r.id,r.id+' · '+r.name)));const id=new URLSearchParams(location.search).get('id');$('#target-object').value=rows.some(r=>r.id===id)?id:rows[0].id;
 $('#target-object').onchange=()=>selectObject().catch(fail);$('#target-variant').onchange=()=>selectVariant().catch(fail);$('#next-object').onclick=()=>{const i=rows.findIndex(r=>r.id===$('#target-object').value);$('#target-object').value=rows[(i+1)%rows.length].id;selectObject().catch(fail);};
 $('#piece-kind').onchange=()=>{selected=0;controls().catch(fail);};$('#piece-enabled').onchange=()=>updateEntry().catch(fail);$('#source-object').onchange=()=>changeSource().catch(fail);for(const id of ['source-variant','source-piece','source-rotation','source-mirror'])$('#'+id).onchange=()=>updateEntry().catch(fail);
 $('#skin-depth').onchange=()=>{recipe.depth=Number($('#skin-depth').value)/100;$('#skin-value').textContent=$('#skin-depth').value+' %';preview().then(piecePreview).catch(fail);};
 $('#saved-variant').onchange=()=>{const v=record.variants.find(v=>v.id===$('#saved-variant').value);recipe=structuredClone(v?.recipe||defaultRecipe(description.object,Number($('#target-variant').value)));$('#variant-name').value=v?.name||'Varianta '+(record.variants.length+1);controls().then(preview).catch(fail);};$('#save-assembly').onclick=()=>save().catch(fail);await selectObject();
}
start().catch(fail);
