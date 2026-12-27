const $=s=>document.querySelector(s);
const categories=['Města','Továrny','Pozemní komunikace','Vlaky','Auta','Lodě','Letadla','Stromy','Objekty na mapě'];
const names={geometry:'Geometrie · bez webových textur',empty:'Nativní díl bez vlastní geometrie',proxy:'Diagnostická náhrada',absent:'3D model ve hře chybí',unexported:'Náhled zatím nevyexportován'};
const el=(tag,text,className)=>{const e=document.createElement(tag);if(text)e.textContent=text;if(className)e.className=className;return e;};
const json=async file=>{const r=await fetch(file.startsWith('/')?file:'/data/'+file);if(!r.ok)throw new Error(`${file}: HTTP ${r.status}`);return r.json();};
const dialog=$('dialog');$('.close').onclick=()=>dialog.close();
function enlarge(element){const copy=element.cloneNode(true);if(element instanceof HTMLCanvasElement)copy.getContext('2d').drawImage(element,0,0);$('#enlarged').replaceChildren(copy);dialog.showModal();}
// The renderer module has no catalog data side effects.
import { createRenderer } from './renderer.js';
import {describePreview,drawTileReference,houseAppearanceSlots,houseSourceGroups,loadConstructionPreview,loadPreview} from './catalog-preview.js';
let draw;try{draw=createRenderer();}catch(error){$('#status').textContent=error.message;}
async function start(){
const {rows,report}=await json('catalog.json');
const provenance=await json('provenance.json');
const proposalResponse=await fetch('/proposal-data/index.json'),proposalIndex=proposalResponse.ok?await proposalResponse.json():null;
const proposals=new Map(proposalIndex?.rows.map(r=>[r.id,r]));
const alternateProposals=proposalIndex?.alternate_appearances??{};
const approvals=await json('/catalog-approvals.json').catch(()=>null);
const approved=new Set(approvals?.approved),savingApprovals=new Set();
const approvalFilter=$('#approval-filter');
approvalFilter.disabled=!approvals;
if(!approvals)approvalFilter.value='all';
// Optional comparison set; the catalog works the same without it.
const blenderObjects=(await json('/blender-data/index.json').catch(()=>null))?.objects??{};
// Objects whose present model already has a Blender shape.
const blenderOrigin=new Set(await json('/blender-data/origin.json').catch(()=>[]));
const blenderFilter=$('#blender-filter');
blenderFilter.disabled=!Object.keys(blenderObjects).length;
if(blenderFilter.disabled)blenderFilter.value='all';
// Preferred model and notes, saved per building and appearance. They never change approvals.
// Without the Blender index the tiles of a large building are unknown, so nothing may be saved then.
const choices=blenderFilter.disabled?undefined:(await json('/model-choices.json').catch(()=>null))?.objects;
const choiceFilter=$('#choice-filter'),noteDrafts=new Map(),savingChoices=new Map();
choiceFilter.disabled=!choices;
if(!choices)choiceFilter.value='all';
// The tiles of one large building share its choice.
const choiceOwner=id=>{const house=blenderObjects[id]?.[0].id.match(/^h(\d+)/);return house?'house-'+house[1]:id;};
const singleModel=id=>!blenderObjects[id]&&proposals.has(id)&&proposals.get(id).status!=='empty';
function choiceMatches(id,wanted){
  if(wanted==='all')return true;
  const saved=choices?.[choiceOwner(id)]??{},noted=Object.values(saved).some(c=>c.note);
  if(wanted==='note')return noted;
  // Without a Blender version there is one model: it is approved, waits for a correction by its note, or is still open.
  if(!blenderObjects[id])return wanted==='new'?approved.has(id):wanted==='open'&&singleModel(id)&&!approved.has(id)&&!noted;
  if(wanted!=='open')return Object.values(saved).some(c=>c.model===wanted);
  return [...new Set(blenderObjects[id]?.map(e=>e.appearance))].some(a=>!saved[a]?.model);
}
window.addEventListener('beforeunload',event=>{if(noteDrafts.size)event.preventDefault();});
$('#catalog-summary').textContent=`${report.rows} položek · ${report.sprites} zdrojových sprites · ${report.proxy} diagnostických náhrad · ${report.absent??0} chybějících 3D modelů. ${report.original_unmapped_rows?`U ${report.original_unmapped_rows} položek chybí přiřazení originálů.`:'Všechny neprázdné položky mají přiřazené originály.'} Základní OpenGFX.`;
$('#object').remove();$('.aside-note').textContent='Otevři skládání dílů, posuď textury a orientaci a ulož vlastní variantu do projektu.';
let category=0,page=0,generation=0;const size=8,cache=new Map();
const observer=new IntersectionObserver(entries=>entries.forEach(entry=>{if(entry.isIntersecting){observer.unobserve(entry.target);entry.target.loadPreview();}}),{rootMargin:'250px'});
const categoryCounts=categories.map((name,i)=>{
  const button=el('button',null,'catalog-category'),count=el('small');
  button.append(el('span',name),count);
  button.onclick=()=>{category=i;page=0;render();};
  $('nav').append(button);
  return count;
});
// Counts decisions, not cards: every appearance of a house is one and the tiles of a large building share one.
const ownerCategory=new Map(rows.map(row=>[row.id,row.category])),decisions=new Map();
for(const id of Object.keys(blenderObjects))for(const e of blenderObjects[id])decisions.set(choiceOwner(id)+':'+e.appearance,{owner:choiceOwner(id),appearance:e.appearance});
function updateCategoryCounts(){
  const tally=category=>{
    const here=owner=>category===undefined||ownerCategory.get(owner)===category,count={new:0,blender:0,open:0,note:0};
    for(const {owner,appearance} of decisions.values())if(here(owner))count[choices[owner]?.[appearance]?.model??'open']++;
    for(const row of rows)if((category===undefined||row.category===category)&&singleModel(row.id))for(const state of ['new','open'])if(choiceMatches(row.id,state))count[state]++;
    for(const [owner,saved] of Object.entries(choices))if(here(owner))count.note+=Object.values(saved).filter(c=>c.note).length;
    return count;
  };
  for(const [i,count] of categoryCounts.entries()){
    const cards=rows.filter(row=>row.category===i).length;
    if(!choices){count.textContent='–';count.title='Výběr se nepodařilo načíst.';continue;}
    const c=tally(i);
    count.textContent=`${c.new} / ${c.blender} / ${c.open} (${c.note})`;
    count.title=`${c.new} nový model, ${c.blender} Blender model, zbývá rozhodnout ${c.open}, s poznámkou ${c.note}, karet ${cards}`;
  }
  const all=choices&&tally();
  $('#choice-totals').textContent=all?`Nový model ${all.new} · Blender model ${all.blender} · zbývá ${all.open} (s poznámkou ${all.note})`:'Výběr se nepodařilo načíst.';
}
updateCategoryCounts();
async function mesh(file){if(!cache.has(file)){cache.set(file,json(file));if(cache.size>24)cache.delete(cache.keys().next().value);}return cache.get(file);}
async function texture(file){const key='texture:'+file;if(!cache.has(key)){const image=new Image();image.src=file;cache.set(key,image.decode().then(()=>image));if(cache.size>24)cache.delete(cache.keys().next().value);}return cache.get(key);}
function approvalControls(article,id){
  const form=el('form',null,'object-approval'),label=el('label'),check=el('input'),save=el('button','Uložit'),status=el('span');
  check.type='checkbox';save.type='submit';status.setAttribute('role','status');
  label.append(check,document.createTextNode(/^house-\d+$/.test(id)?' Schválen hotový vzhled':' Schváleno'));form.append(label,save,status);
  article.updateApproval=(message)=>{
    check.checked=approved.has(id);
    article.toggleAttribute('data-approved',check.checked);
    check.disabled=!approvals||savingApprovals.has(id);save.disabled=true;
    status.textContent=message??(!approvals?'Schválení se nepodařilo načíst.':savingApprovals.has(id)?'Ukládám…':check.checked?'Uloženo · uzamčeno':'Ke kontrole');
  };
  check.onchange=()=>{
    save.disabled=check.checked===approved.has(id);
    status.textContent=save.disabled?(check.checked?'Uloženo · uzamčeno':'Ke kontrole'):'Změnu potvrď uložením.';
  };
  article.saveApproval=async checked=>{
    if(!approvals||savingApprovals.has(id))return;
    savingApprovals.add(id);check.disabled=true;save.disabled=true;status.textContent='Ukládám…';
    article.updateChoice?.();
    let message,saved=false;
    try{
      const response=await fetch('/catalog-approvals/'+encodeURIComponent(id)+'.json',{
        method:'POST',headers:{'Content-Type':'application/json'},
        body:JSON.stringify({approved:checked,selection:checked?article.approvalSelection?.():undefined}),
      });
      if(!response.ok)throw Error('Schválení se nepodařilo uložit.');
      const result=await response.json();
      if(result.approved)approved.add(id);else approved.delete(id);
      saved=true;
      message=result.approved?'Uloženo · uzamčeno':'Uloženo · odemčeno';
    }catch{message='Uložení se nezdařilo. Zkus to znovu.';}
    finally{
      savingApprovals.delete(id);
      updateCategoryCounts();
      const shown=document.getElementById(id);
      shown?.updateApproval(message);shown?.updateChoice?.(message);
      if(saved)leaveDecided(choiceOwner(id));
    }
  };
  form.onsubmit=event=>{event.preventDefault();if(!save.disabled)article.saveApproval(check.checked);};
  article.updateApproval();
  return form;
}
function choiceControls(article,id,getAppearance){
  const owner=choiceOwner(id),form=el('form',null,'model-choice'),status=el('span'),buttons={};
  const saved=()=>choices?.[owner]?.[getAppearance()],key=()=>owner+':'+getAppearance();
  status.setAttribute('role','status');
  const row=el('div',null,'model-choice-buttons');
  if(blenderObjects[id])for(const [model,text] of [['new','Vybrat nový model'],['blender','Vybrat Blender model']]){
    const button=el('button',text);button.type='button';button.dataset.model=model;buttons[model]=button;
    button.onclick=event=>{if(event.detail>1)return;const draft=noteDrafts.get(key());send({model:saved()?.model===model?null:model,...(draft===undefined?{}:{note:draft})});};row.append(button);
  }
  const approve=singleModel(id)?el('button'):null;
  if(approve){approve.type='button';approve.dataset.approve='';approve.onclick=event=>{if(event.detail<2)article.saveApproval(!approved.has(id));};row.append(approve);}
  const label=el('label','Poznámky – co změnit'),note=el('textarea'),save=el('button','Uložit poznámku');
  note.rows=3;note.maxLength=4000;note.placeholder='Napiš, co na modelu opravit a ve kterém pohledu (0°, 90°, 180°, 270°)…';
  save.type='submit';label.append(note);
  const footer=el('div',null,'model-choice-footer');footer.append(save,status);
  if(row.children.length)form.append(row);
  const others=el('p',null,'caption');
  form.append(label,footer,others);
  const showOthers=()=>{
    const slots=blenderObjects[id]?houseAppearanceSlots(id):[0];
    others.textContent=slots.length<2?'':'Ostatní provedení: '+slots.flatMap((slot,i)=>{
      if(slot===getAppearance())return [];
      const c=choices?.[owner]?.[slot];
      return ['ABCD'[i]+' – '+(c?.model==='new'?'nový model':c?.model==='blender'?'Blender model':'zatím nevybráno')+(c?.note?', má poznámku':'')];
    }).join(' · ');
  };
  article.updateChoice=message=>{
    const current=saved(),draft=noteDrafts.get(key());
    for(const [model,button] of Object.entries(buttons)){
      const on=current?.model===model;
      button.disabled=!choices||savingChoices.has(owner);button.setAttribute('aria-pressed',String(on));
      button.textContent=(on?'✓ Vybrán ':'Vybrat ')+(model==='new'?'nový model':'Blender model');
    }
    if(approve){
      approve.disabled=!approvals||savingApprovals.has(id);approve.setAttribute('aria-pressed',String(approved.has(id)));
      approve.textContent=approved.has(id)?'✓ Schválen nový model':'Schválit nový model';
    }
    article.dataset.choice=approve?(approved.has(id)?'new':''):current?.model??'';
    showOthers();
    const text=draft??current?.note??'';
    if(note.value!==text)note.value=text;
    note.disabled=!choices;save.disabled=!choices||draft===undefined;
    status.textContent=savingChoices.has(owner)?'Ukládám…':message??(!choices?'Výběr se nepodařilo načíst.':draft!==undefined?'Poznámka není uložená.':approve&&!approved.has(id)&&current?.note?'Čeká na opravu podle poznámky.':'');
  };
  // Requests of one building go out one after another, so an older answer never replaces a newer one.
  let queue=Promise.resolve();
  function send(change){
    const appearance=getAppearance(),draftKey=key();
    const siblings=()=>[...document.querySelectorAll('#rows article')].filter(other=>other.updateChoice&&choiceOwner(other.id)===owner);
    savingChoices.set(owner,(savingChoices.get(owner)??0)+1);
    for(const other of siblings())other.updateChoice();
    queue=queue.then(async()=>{
      let message='Uloženo';
      try{
        const response=await fetch('/model-choices/'+encodeURIComponent(owner)+'.json',{
          method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({appearance,...change}),
        });
        if(!response.ok)throw Error('HTTP '+response.status);
        (choices[owner]??={})[appearance]=await response.json();
        if(change.note!==undefined&&noteDrafts.get(draftKey)===change.note)noteDrafts.delete(draftKey);
      }catch{message='Uložení se nezdařilo. Zkus to znovu.';}
      if(savingChoices.get(owner)>1)savingChoices.set(owner,savingChoices.get(owner)-1);else savingChoices.delete(owner);
      if(message==='Uloženo'&&noteDrafts.has(draftKey))message='Poznámka není uložená.';
      updateCategoryCounts();
      for(const other of siblings())other.updateChoice(other.id===id?message:undefined);
      if(message==='Uloženo'&&change.model!==undefined)leaveDecided(owner);
    });
  }
  const sendNote=()=>{const draft=noteDrafts.get(key());if(draft!==undefined)send({note:draft});};
  note.oninput=()=>{
    if(!savingChoices.has(owner)&&note.value===(saved()?.note??''))noteDrafts.delete(key());else noteDrafts.set(key(),note.value);
    save.disabled=!noteDrafts.has(key());status.textContent=save.disabled?'':'Poznámka není uložená.';
  };
  note.onchange=sendNote;
  form.onsubmit=event=>{event.preventDefault();sendNote();};
  article.updateChoice();
  return form;
}
function card(row,epoch){
  const article=el('article');article.id=row.id;const proposal=proposals.get(row.id),authored=proposal?.status==='authored',authoredObject=proposal?.status==='authored-object',manual=authored||authoredObject,automatic=proposal?.status==='automatic-uv';
  const reserved=proposal?.status==='empty'&&row.status!=='empty';
  const title=el('div',null,'object-title'),heading=el('div');heading.append(el('p',`${row.id} · ${['Temperate','Arctic','Tropic','Toyland'][row.climate]}`,'eyebrow'),el('h2',authoredObject||reserved?proposal.name:row.name));const badges=el('div',null,'badges');badges.append(el('span',manual?'Nový model · UV textury':automatic?'Automatické UV textury':names[reserved?'empty':row.status],'badge'));if(blenderOrigin.has(row.id))badges.append(el('span','Model z Blenderu','badge blender-badge'));if(blenderObjects[row.id])badges.append(el('span','Nová verze z Blenderu k výběru','badge blender-badge'));title.append(heading,badges);article.append(title,el('p',authored?'Dopracovaný ruční návrh se skutečnými texturami OpenGFX. Výchozí pohled ukazuje dokončenou stavbu.':authoredObject?'Dopracovaný tvar a UV textury z OpenGFX.':automatic?'Původní geometrie s opakovanými materiály OpenGFX. Textury a jejich přiřazení čekají na tvoje posouzení.':reserved?'Vyhrazená položka bez vlastního prostorového dílu.':row.note||'Současný model, bez vizuálního schválení.','scope'));
  {const link=el('a','Návrh');link.href=proposal?.href||(row.id==='house-0'?'/house-0-study.html':'/object-study.html?id='+encodeURIComponent(row.id));const labels={authored:'individuální 3D návrh','authored-object':'individuální 3D návrh','automatic-uv':'automatické UV · tvar původního modelu',proxy:'vlastní model čeká',absent:'model čeká',empty:'nativní prázdný stav','needs-uv':'čeká na UV'};const p=el('p',null,'scope');p.append(link,document.createTextNode(' · '+(labels[proposal?.status]||'dávka návrhů není připravená')));article.append(p);}
  if(authored&&['house-0','house-1'].includes(row.id)){const p=el('p',null,'scope'),link=el('a','Segmenty 1–4 · sestavit zadní stranu');link.href='/segment-editor.html?id='+row.id;p.append(link);article.append(p);}
  if(!reserved){const p=el('p',null,'scope'),link=el('a','Skládat 8 dílů a dělené fasády');link.href='/assembly-editor.html?id='+encodeURIComponent(row.id);p.append(link);article.append(p);}
  const actions=[...article.querySelectorAll('a')].map(link=>link.parentElement);
  const approval=approvalControls(article,row.id);article.append(approval);
  if(reserved){article.loadPreview=()=>{};return article;}
  const comparison=el('div',null,'comparison'),original=el('section',null,'original'),model=el('section',null,'model');original.append(el('h3',`Originál · OpenGFX ${provenance.version}`));
  const groups=houseSourceGroups(row.id,row.sprites);
  const strip=el('div',null,'sprite-strip'),spriteCount=el('p');
  original.append(spriteCount,strip);
  function showSprites(sprites){
  strip.replaceChildren();strip.scrollLeft=0;
  spriteCount.textContent=`${sprites.length} unikátních zdrojových spritů.`+(groups.length===1?' Stavy a varianty nejsou další úhly kamery.':'');
  // Každý originál dvakrát: zvětšeně, aby šly přečíst tvary, a v původní
  // velikosti vedle toho, protože ta říká, kolik obrazové informace vlastně je.
  for(const sprite of sprites){
    const button=el('button',null,'sprite-button');
    button.setAttribute('aria-label',`Zvětšit ${row.id} sprite ${sprite.id}`);
    const box=el('div',null,'sprite-box'),image=el('img');
    image.loading='lazy';image.src='/data/'+sprite.file;image.alt=`Sprite ${sprite.id} zvětšený`;
    image.style.width=`${sprite.width*2}px`;
    image.onerror=()=>{button.append(el('span','Chyba média'));};
    box.append(image);
    const native=el('div',null,'sprite-native'),small=el('img');
    small.loading='lazy';small.src='/data/'+sprite.file;small.alt=`Sprite ${sprite.id} v původní velikosti`;
    small.width=sprite.width;small.height=sprite.height;
    native.append(small,el('span',`1:1 · ${sprite.width}×${sprite.height}`));
    button.append(box,native,el('span',`#${sprite.id}`));
    button.onclick=()=>enlarge(image);
    strip.append(button);
  }
  }
  showSprites(groups[0]);
  const missingSources=[];
  if(!row.sprites.length)missingSources.push(el('p',row.source_status==='none'?'Tento prázdný nebo rezervovaný nativní stav nemá vlastní sprite.':'Přiřazení původních spritů zatím není dokončené.'));
  if(row.missing_sprites.length)missingSources.push(el('p',`Nedostupné sprite IDs: ${row.missing_sprites.join(', ')}`));
  original.append(...missingSources);
  if(authoredObject)describePreview(row,proposal,mesh).then(({sprites})=>{
    if(epoch!==generation||!article.isConnected||sprites===row.sprites)return;
    showSprites(sprites);
    missingSources.forEach(note=>note.remove());
  }).catch(error=>console.warn('Předlohy návrhu se nepodařilo načíst.',error));
  const label=el('label',authored?'Herní stav ':'Varianta '),select=el('select');select.setAttribute('aria-label',`${authored?'Herní stav':'Varianta'} ${row.id}`);if(!manual)for(const [i,v] of row.variants.entries()){const o=el('option',v.label);o.value=i;select.append(o);}label.append(select);label.style.display=manual?'none':'';const views=el('div',null,'views');model.append(el('h3',manual?'Nový model · čtyři pohledy':automatic?'Texturovaný návrh · čtyři pohledy':'Současné 3D · čtyři pohledy'));if(manual||row.variants.length)model.append(label);model.append(views);comparison.append(original,model);article.append(comparison);
  const blenderEntries=blenderObjects[row.id]??[],blenderSection=blenderEntries.length?el('section',null,'blender'):null;
  let blenderShown;
  async function showBlender(){
    if(!blenderSection)return;
    const entry=blenderEntries.find(e=>e.appearance===selectedAppearance&&(e.variant===null||e.variant===Number(select.value)));
    if(blenderShown===(entry??null))return;
    blenderShown=entry??null;
    const heading=el('h3','Verze z Blenderu · čtyři pohledy');
    if(!entry){blenderSection.replaceChildren(heading,el('p','Tento stav v Blenderu postavený není.','caption'));return;}
    const grid=el('div',null,'views'),percent=n=>n===null?'–':Math.round(n*100)+' %';
    const table=el('table',null,'blender-scores'),line=(...cells)=>{const tr=el('tr');tr.append(...cells.map((c,i)=>el(i?'td':'th',String(c))));table.append(tr);};
    line('Pohled 0°','Schválený','Blender');
    if(entry.blender.exact!==undefined){line('Stejné barvy jako originál',percent(entry.approved.exact),percent(entry.blender.exact));line('Shoda obrysu',percent(entry.approved.skyline),percent(entry.blender.skyline));}
    line('Trojúhelníky',entry.approved.triangles,entry.blender.triangles);
    blenderSection.replaceChildren(heading,table,grid,el('p',(entry.variant===null?'Vždy dokončená stavba. ':'')+'Schválení se týká modelu nahoře. Kliknutím zvětšíš.','caption'));
    if(!draw)return;
    try{
      const model=await mesh('/blender-data/'+entry.file),image=await texture('/blender-data/'+model.texture_file);
      if(epoch!==generation||blenderShown!==entry||!article.isConnected)return;
      for(const yaw of [0,90,180,270]){
        const button=el('button',null,'view-button'),canvas=el('canvas');canvas.width=480;canvas.height=360;
        button.setAttribute('aria-label',`Zvětšit ${row.id} z Blenderu, pohled ${yaw}`);
        draw({...model,texture:image},yaw,canvas);
        button.append(canvas,el('span',`${yaw}°`));button.onclick=()=>enlarge(canvas);grid.append(button);
      }
    }catch(error){if(blenderShown===entry)grid.replaceChildren(el('p',`Chyba náhledu: ${error.message}`));}
  }
  if(blenderSection)comparison.append(blenderSection);
  let selectedAppearance=0;
  article.insertBefore(choiceControls(article,row.id,()=>selectedAppearance),comparison.nextSibling);
  if(groups.length>1){
    const appearance=el('select'),chooser=el('label','Provedení domu '),pending=el('section');
    const slots=houseAppearanceSlots(row.id),labels='ABCD';
    const available=Array.isArray(alternateProposals)?(alternateProposals.includes(row.id)?[2]:[]):alternateProposals[row.id]??[];
    const alternateLink=el('a');
    const alternateAction=el('p',null,'scope');
    alternateAction.append(alternateLink);alternateAction.hidden=true;
    if(authored&&available.length)article.insertBefore(alternateAction,comparison);
    appearance.setAttribute('aria-label','Provedení domu '+row.id);
    for(const [i,sprites] of groups.entries()){
      const option=el('option',`Provedení ${labels[i]} · #${sprites.at(-1)?.id??'?'}`);
      option.value=i;appearance.append(option);
    }
    chooser.append(appearance);original.insertBefore(chooser,spriteCount);
    pending.append(el('h3','3D návrh provedení'),el('p','Samostatný 3D návrh tohoto provedení zatím chybí.'));
    pending.hidden=true;comparison.append(pending);
    appearance.onchange=()=>{
      const i=Number(appearance.value),isAlternate=i!==0;
      selectedAppearance=slots[i];
      article.updateChoice();
      const hasAlternate=authored&&available.includes(selectedAppearance);
      showSprites(groups[i]);
      model.hidden=isAlternate&&!hasAlternate;pending.hidden=!isAlternate||hasAlternate;
      approval.style.display=isAlternate?'none':'';
      for(const action of actions)action.hidden=isAlternate;
      alternateAction.hidden=!hasAlternate;
      alternateLink.textContent='Návrh provedení '+labels[i];
      alternateLink.href='/house-study.html?id='+encodeURIComponent(row.id)+'&appearance='+selectedAppearance;
      presentation=undefined;constructionStep=null;
      select.replaceChildren();steps.replaceChildren();steps.remove();segmentNote?.remove();
      if(!model.hidden)preview();
      else selection++;
    };
  }
  let selection=0,presentation,segmentNote,constructionStep=null;
  article.approvalSelection=()=>presentation?{appearance:selectedAppearance,variant:authored?presentation.selected:Number(select.value)}:undefined;
  async function showTileReferences(description){
    const drawn=await Promise.all(description.tileReferences.map(drawTileReference));
    if(presentation!==description||epoch!==generation||!article.isConnected)return;
    strip.prepend(...drawn.map(({canvas,caption})=>{
      const button=el('button',null,'sprite-button'),box=el('div',null,'sprite-box');
      button.setAttribute('aria-label','Zvětšit '+caption);
      box.append(canvas);button.append(box,el('span',caption));button.onclick=()=>enlarge(canvas);
      return button;
    }));
  }
  const steps=el('div',null,'construction-steps');
  steps.setAttribute('role','group');steps.setAttribute('aria-label','Průběh stavby '+row.id);
  function showConstruction(){
    const nativeOption=el('option','Vyber původní stav');nativeOption.value='';
    select.prepend(nativeOption);select.value='';
    constructionStep=3;
    for(const [i,name] of ['Začátek','První konstrukce','Rozestavěno','Hotovo'].entries()){
      const button=el('button',`${i+1} · ${name}`);button.type='button';
      button.onclick=()=>{constructionStep=i;select.value='';preview();};
      steps.append(button);
    }
    model.insertBefore(steps,label);
  }
  function loading(){views.replaceChildren();for(const yaw of [0,90,180,270]){const frame=el('div',null,'view-button');frame.append(el('div','Načítám náhled…','preview-space'),el('span',`${yaw}°`));views.append(frame);}}
  if((manual||row.variants.length)&&row.status!=='empty')loading();
  async function preview(){const token=++selection;if(row.status!=='empty')loading();if(!draw){showBlender();views.replaceChildren(el('p','WebGL 2 není dostupné.'));return;}try{
    if(!presentation){const d=await describePreview(row,proposal,mesh,selectedAppearance);if(epoch!==generation||token!==selection||!article.isConnected)return;presentation=d;if(manual){for(const [i,v] of d.variants.entries()){const o=el('option',v.label);o.value=i;select.append(o);}select.value=String(d.selected);if(authored||d.variants.length>1)label.style.display='';if(d.construction)showConstruction();if(d.tileReferences?.length)showTileReferences(d).catch(error=>console.warn('Sestavená předloha se nepodařila načíst.',error));}}
    if(!presentation.variants.length){views.replaceChildren(el('p',row.status==='absent'?'Současný 3D renderer tento objekt zatím neimplementuje.':'Geometrie tohoto objektu zatím není vyexportovaná.'));return;}
    showBlender();
    [...steps.children].forEach((button,i)=>button.setAttribute('aria-pressed',String(i===constructionStep)));
    const data=constructionStep===null?await loadPreview(presentation,Number(select.value),mesh,texture):await loadConstructionPreview(presentation,constructionStep,mesh,texture);if(epoch!==generation||token!==selection||!article.isConnected)return;
    if(data.assembly_recipe||data.facade_pairs||data.segment_pairs||data.segment_choice){if(!segmentNote)segmentNote=el('p',null,'caption');const edges=['1–2','2–3','3–4','4–1'];segmentNote.textContent=data.assembly_recipe?'Uložená skládanka · 8 dílů a dělené fasády':data.facade_pairs?'Celé fasády: '+data.facade_pairs.map(p=>edges[p.from-1]+' → '+edges[p.to-1]+' ('+p.source+')').join(' / ')+' · textura, okna a římsy až nahoru':data.segment_pairs?'Páry: '+data.segment_pairs.map(p=>p.from+' → '+p.to+' ('+p.source+')').join(' / ')+' · tvar i UV v celé výšce Z':'Část 4 ← '+data.segment_choice.source_object+' / segment '+data.segment_choice.source_segment+' · uložené přiřazení';model.insertBefore(segmentNote,views);}else segmentNote?.remove();
    if(data.variant_warning){if(!segmentNote)segmentNote=el('p',null,'caption');segmentNote.textContent=data.variant_warning;model.insertBefore(segmentNote,views);}
    if(data.construction_note){if(!segmentNote)segmentNote=el('p',null,'caption');segmentNote.textContent=data.construction_note;model.insertBefore(segmentNote,views);}
    views.replaceChildren();if(!data.parts.length){views.append(el('p','Tento stav nemá vlastní prostorový díl.'));return;}for(const yaw of [0,90,180,270]){const button=el('button',null,'view-button');button.setAttribute('aria-label',`Zvětšit ${row.id} pohled ${yaw}`);const canvas=el('canvas');canvas.width=480;canvas.height=360;draw(data,yaw,canvas);button.append(canvas,el('span',`${yaw}°`));button.onclick=()=>enlarge(canvas);views.append(button);}}catch(error){if(epoch===generation&&token===selection&&article.isConnected)views.replaceChildren(el('p',`Chyba náhledu: ${error.message}`));}}
  select.onchange=()=>{constructionStep=select.value===''?3:null;preview();};article.loadPreview=()=>{if(!model.hidden)preview();};
  // A filtered card opens on the appearance that made it match.
  article.showMatching=()=>{
    if(choiceFilter.value==='all'||!blenderObjects[row.id]||groups.length<2)return;
    const saved=choices?.[choiceOwner(row.id)]??{},wanted=choiceFilter.value;
    const i=houseAppearanceSlots(row.id).findIndex(a=>wanted==='open'?!saved[a]?.model:wanted==='note'?saved[a]?.note:saved[a]?.model===wanted);
    const appearance=original.querySelector('select');
    if(i>=0&&appearance.value!==String(i)){appearance.value=String(i);appearance.onchange();}
  };
  article.showMatching();
  const history=el('a','Postup a historie schválení');history.href='/catalog-history/'+encodeURIComponent(row.id)+'.json';
  const details=el('details'),summary=el('summary','Původ a rozsah');details.append(summary,el('p',manual?`${row.id}. Ručně dopracovaný katalogový model, skutečný atlas a UV OpenGFX 8.0 / GPL v2. ${authored?'Stavební stavy a podrobné zdroje jsou přes odkaz Návrh.':'Zdroje textur a stažení modelu jsou v odkazu Návrh.'}`:`${row.id}. Zdrojové pixely: připnutý OpenGFX 8.0. Produkční geometrie ve známém stavu, případně výslovně označený proxy. Webové světlo a barvy; nejde o screenshot hry. GPL v2. Zdrojové runtime textury zatím nejsou součástí webového rendereru.`),history);article.append(details);return article;
}
let listed=[];
// Paging keeps the list, so cards decided on this page do not shift the next one.
function render(keepList=false){generation++;observer.disconnect();document.querySelectorAll('nav button').forEach((b,i)=>{if(i===category)b.setAttribute('aria-current','page');else b.removeAttribute('aria-current');});
  if(!keepList)listed=rows.filter(rowMatches);
  page=Math.min(page,Math.max(1,Math.ceil(listed.length/size))-1);$('#rows').replaceChildren();fillPage();}
function rowMatches(r){
  const q=$('#search').value.trim().toLocaleLowerCase(),state=$('#coverage').value,approval=approvalFilter.value;
  const proposal=proposals.get(r.id),status=proposal?.status==='authored-object'?'geometry':proposal?.status==='empty'?'empty':r.status;
  return r.category===category&&(state==='all'||status===state)&&
    (approval==='all'||approved.has(r.id)===(approval==='approved'))&&
    (blenderFilter.value==='all'||blenderObjects[r.id]?.some(e=>blenderFilter.value==='any'||e.verdict==='better'))&&choiceMatches(r.id,choiceFilter.value)&&`${r.id} ${r.name} ${proposal?.name??''}`.toLocaleLowerCase().includes(q);
}
// Adds the cards still missing on this page and updates the counts.
function fillPage(){
  const pages=Math.max(1,Math.ceil(listed.length/size));
  $('#counts').textContent=`${listed.length} položek · celkem ${rows.length}`;$('#page').textContent=`${page+1} / ${pages}`;$('#previous').disabled=page===0;$('#next').disabled=page+1>=pages;
  for(const row of listed.slice(page*size,(page+1)*size))if(!document.getElementById(row.id)){const c=card(row,generation);$('#rows').append(c);observer.observe(c);}
  $('#status').textContent=listed.length?'':'Žádný odpovídající objekt.'+(choiceFilter.value==='all'?'':' Všechny uvidíš volbou „Tvůj výběr: Všechny“.');
}
// A decided card that no longer fits the filter makes room for the next one; the other cards stay untouched.
function leaveDecided(owner){
  if([...noteDrafts.keys()].some(key=>key.startsWith(owner+':')))return;
  // Earlier pages keep their rows, so the current page does not shift.
  const gone=new Set(listed.slice(page*size).filter(r=>choiceOwner(r.id)===owner&&!rowMatches(r)).map(r=>r.id));
  for(const c of document.querySelectorAll('#rows article'))if(!gone.has(c.id)&&choiceOwner(c.id)===owner)c.showMatching?.();
  if(!gone.size)return;
  const cards=[...document.querySelectorAll('#rows article')],first=cards.findIndex(c=>gone.has(c.id)),top=cards[first]?.getBoundingClientRect().top;
  const next=cards.slice(first+1).find(c=>!gone.has(c.id))?.id;
  listed=listed.filter(r=>!gone.has(r.id));
  for(const c of cards)if(gone.has(c.id)){observer.unobserve(c);c.remove();}
  if(page&&page*size>=listed.length){page--;render(true);window.scrollTo(0,0);return;}
  fillPage();
  if(first<0)return;
  const place=document.getElementById(next)??document.querySelectorAll('#rows article')[first]??$('#rows').lastElementChild;
  if(place)window.scrollBy(0,place.getBoundingClientRect().top-Math.max(top,0));
}
$('#search').oninput=()=>{page=0;render();};$('#coverage').onchange=approvalFilter.onchange=blenderFilter.onchange=choiceFilter.onchange=()=>{page=0;render();};$('#previous').onclick=()=>{page--;render(true);window.scrollTo(0,0);};$('#next').onclick=()=>{page++;render(true);window.scrollTo(0,0);};render();
}
start().catch(error=>{$('#status').textContent=`Katalog není dostupný: ${error.message}`;});
