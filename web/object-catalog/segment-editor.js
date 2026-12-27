import {createRenderer} from './renderer.js';
import {applyChoice,choiceKey,readChoice,screenSegment} from './segment-model.js';
import {facadeNames} from './facade-model.js';
const $=s=>document.querySelector(s),houses=['house-0','house-1'],cache=new Map();
const json=async url=>{if(!cache.has(url))cache.set(url,fetch(url).then(r=>{if(!r.ok)throw Error(url+': HTTP '+r.status);return r.json();}));return cache.get(url);};
const image=async url=>{if(!cache.has(url)){const i=new Image();i.src=url;cache.set(url,i.decode().then(()=>i));}return cache.get(url);};
let manifest,catalog,currentModel,currentReference,generation=0,sourceCentre=[240,260];
const draw=createRenderer(),option=(value,text)=>{const o=document.createElement('option');o.value=value;o.textContent=text;return o;};
function rule(index){const prefix='#pair'+(index+1);return {source:$(prefix+'-house').value,from:Number($(prefix+'-from').value),to:Number($(prefix+'-to').value)};}
function choice(){const mode=$('#compose-mode').value;return mode==='original'?{mode}:{mode,...(mode==='facades'?{target:$('#target-house').value}:{}),pairs:[rule(0),...($('#pair2-enabled').checked?[rule(1)]:[])]};}
function scopeControls(){const facade=$('#compose-mode').value==='facades',names=facade?facadeNames:['1 · levý','2 · přední','3 · pravý','4 · zadní návrh'];for(let i=1;i<=2;i++)for(const suffix of ['from','to']){const s=$('#pair'+i+'-'+suffix),v=s.value;s.replaceChildren(...names.map((n,k)=>option(k+1,n)));s.value=v;}document.querySelectorAll('[data-segment]').forEach((b,i)=>b.textContent=names[i]);$('#source-pick-title').textContent=facade?'Zdrojová fasáda · hrana mezi segmenty':'Zdrojový segment';$('#full-height-note').textContent=facade?'Celá boční hrana včetně horních pater: okna, římsy a UV se přizpůsobí výšce cílové fasády. Červeně je vyznačena celá stěna.':'Celá čtvrtina včetně geometrie a UV. Výška zdrojového dílu se nemění.';$('.segment-help').textContent=facade?'Vyber celou hranu mezi dvěma očíslovanými segmenty tlačítkem nebo v páru. Obrázek je předloha; skládají se fasády stejného stavebního stavu.':'Klikni na číslo nebo vyber segment níže. Dělení odpovídá půdorysu. Obrázek je předloha; skládají se prostorové díly stejného stavebního stavu.';$('#source-canvas').style.cursor=facade?'default':'crosshair';}
function pairControls(){const enabled=$('#pair2-enabled').checked;$('#pair2-rule').disabled=!enabled;$('#reference-pair').options[1].disabled=!enabled;if(!enabled)$('#reference-pair').value='0';}
function beginUpdate(message){generation++;$('#editor-status').textContent=message;$('#save-choice').disabled=true;return generation;}
function labels(ctx,ids,cy=260){
  for(const [i,[x,y]] of [[42,cy],[240,338],[438,cy],[240,24]].entries()){
    ctx.beginPath();ctx.arc(x,y,15,0,Math.PI*2);ctx.fillStyle='#fff';ctx.fill();ctx.lineWidth=2;ctx.strokeStyle=ids[i]===4?'#dc4936':'#68766a';ctx.stroke();ctx.fillStyle=ids[i]===4?'#b43322':'#24332d';ctx.font='bold 17px system-ui';ctx.textAlign='center';ctx.textBaseline='middle';ctx.fillText(ids[i],x,y);
  }
}
function modelOverlay(canvas,model,yaw){
  if(!$('#show-segments').checked)return;
  const ctx=canvas.getContext('2d'),a=yaw*Math.PI/180+Math.PI/4,e=model.preview_elevation??.55,b=model.preview_bounds,centre=b[0].map((v,k)=>(v+b[1][k])/2),extent=Math.hypot(...b[1].map((v,k)=>v-b[0][k]))*.62;
  function project(v){const p=v.map((x,k)=>x-centre[k]);return [240+(p[0]*Math.cos(a)-p[2]*Math.sin(a))/(extent*4/3)*240,180-(-p[0]*Math.sin(a)*Math.sin(e)+p[1]*Math.cos(e)-p[2]*Math.cos(a)*Math.sin(e))/extent*180];}
  ctx.lineWidth=2.5;ctx.strokeStyle='#dc4936';for(const [v,w] of [[[-.12,0,.5],[1.12,0,.5]],[[.5,0,-.12],[.5,0,1.12]]]){const p=project(v),q=project(w);ctx.beginPath();ctx.moveTo(...p);ctx.lineTo(...q);ctx.stroke();}labels(ctx,yaw===180?[3,4,1,2]:[1,2,3,4]);
  for(const frame of model.facade_guides||[]){ctx.beginPath();for(const [i,v] of frame.entries()){const p=project(v);if(i===0)ctx.moveTo(...p);else ctx.lineTo(...p);}ctx.closePath();ctx.stroke();}
}
function reference(){
  if(!currentReference)return;
  const c=$('#source-canvas'),ctx=c.getContext('2d'),i=currentReference,scale=Math.min(4,280/i.height,380/i.width),w=i.width*scale,h=i.height*scale,x=(480-w)/2,y=(360-h)/2;
  ctx.fillStyle='#f0f2ec';ctx.fillRect(0,0,480,360);ctx.imageSmoothingEnabled=false;ctx.drawImage(i,x,y,w,h);sourceCentre=[240,y+(i.height-16)*scale];
  if($('#show-segments').checked){ctx.strokeStyle='#dc4936';ctx.lineWidth=3;for(const sign of [-1,1]){ctx.beginPath();ctx.moveTo(65,sourceCentre[1]-sign*87.5);ctx.lineTo(415,sourceCentre[1]+sign*87.5);ctx.stroke();}labels(ctx,[1,2,3,4],Math.min(300,sourceCentre[1]));}
}
function pictures(){
  if(!currentModel)return;
  for(const [id,yaw] of [['#front-canvas',0],['#rear-canvas',180]]){const c=$(id);draw(currentModel,yaw,c);modelOverlay(c,currentModel,yaw);}reference();
  const c=document.createElement('canvas');c.width=960;c.height=400;const ctx=c.getContext('2d');ctx.fillStyle='#f0f2ec';ctx.fillRect(0,0,960,400);ctx.fillStyle='#24332d';ctx.font='18px system-ui';ctx.fillText('Zepředu · 2 vpředu',20,27);ctx.fillText('Zezadu · 4 vpředu',500,27);ctx.drawImage($('#front-canvas'),0,40);ctx.drawImage($('#rear-canvas'),480,40);
  $('#pair-image').src=c.toDataURL('image/png');
}
async function preview(){
  const token=beginUpdate('Skládám zvolené páry…'),id=$('#target-house').value,state=Number($('#target-state').value),c=choice();
  const raw=await json('/proposal-data/'+id+'/'+manifest.native[state].file),texture=await image('/proposal-data/'+id+'/'+raw.texture_file),model=await applyChoice({...raw,texture},c,state,json,image);
  if(token!==generation)return;currentModel=model;
  const name=q=>c.mode==='facades'?facadeNames[q-1].split(' · ')[0]:q;
  $('#mapping-summary').textContent=c.mode==='original'?'Původní návrh beze změny':c.pairs.map((p,i)=>'Pár '+(i+1)+': '+name(p.from)+' → '+name(p.to)+' ('+p.source+')').join('\n');
  const replaced=c.mode==='original'?[]:c.pairs.map(p=>p.to);$('#unchanged-segments').textContent=c.mode==='facades'?'Celé fasády: textura, okna a římsy až nahoru. Střecha a výška cílového domu zůstávají.':'Beze změny: '+[1,2,3,4].filter(q=>!replaced.includes(q)).join(', ')+'. Tvar i textura se přenášejí v celé výšce.';
  document.querySelectorAll('[data-segment]').forEach(b=>b.setAttribute('aria-pressed',String(Number(b.dataset.segment)===rule(Number($('#reference-pair').value)).from)));
  pictures();$('#save-choice').disabled=false;$('#editor-status').textContent='Stejný dům ze dvou stran. Vpravo je část 4 vpředu, část 2 vzadu.';$('#save-status').textContent='Pracovní náhled. Volbu uložíš tlačítkem níže.';return true;
}
async function sourceReferences(){
  const index=Number($('#reference-pair').value),source=rule(index).source,row=catalog.rows.find(r=>r.id===source),m=await json('/proposal-data/'+source+'/manifest.json'),state=Number($('#target-state').value);
  if(index!==Number($('#reference-pair').value)||source!==rule(index).source)return;
  $('#source-sprite').replaceChildren(...row.sprites.map(s=>option(s.id,'#'+s.id+(s.id===m.native[state].source_sprite?' · aktuální stav':''))));$('#source-sprite').value=String(m.native[state].source_sprite);
  await loadReference();
}
async function loadReference(){const url='/data/sprites/0/'+$('#source-sprite').value+'.png',i=await image(url);if(url.endsWith('/'+$('#source-sprite').value+'.png')){currentReference=i;reference();}}
async function selectState(){
  const token=beginUpdate('Načítám zvolený stav…'),id=$('#target-house').value,state=Number($('#target-state').value),saved=readChoice(id,state);
  const defaults=[{source:id,from:1,to:4},{source:id,from:2,to:3}],pairs=['pairs','facades'].includes(saved?.mode)?saved.pairs:saved?.mode==='mirror'?[{source:saved.source,from:saved.segment,to:4}]:defaults;
  for(let i=0;i<2;i++){const p=pairs[i]||defaults[i],prefix='#pair'+(i+1);$(prefix+'-house').value=p.source;$(prefix+'-from').value=String(p.from);$(prefix+'-to').value=String(p.to);}
  $('#compose-mode').value=saved?.mode==='original'?'original':saved?.mode==='pairs'||saved?.mode==='mirror'?'pairs':'facades';scopeControls();$('#pair2-enabled').checked=pairs.length===2;$('#reference-pair').value='0';pairControls();await sourceReferences();if(token!==generation)return;const rendered=await preview();
  if(saved&&rendered)$('#save-status').textContent='Načtené uložené přiřazení pro tento stav.';
}
async function selectHouse(){
  const token=beginUpdate('Načítám zvolený dům…'),id=$('#target-house').value,m=await json('/proposal-data/'+id+'/manifest.json');if(token!==generation||id!==$('#target-house').value)return;manifest=m;$('#target-state').replaceChildren(...manifest.native.map((s,i)=>option(i,s.name)));$('#target-state').value=String(manifest.native.length-1);
  $('#target-title').textContent=id+' · '+catalog.rows.find(r=>r.id===id).name;$('#study-link').href='/'+id+'-study.html';history.replaceState(null,'','?id='+id);await selectState();
}
function fail(e){$('#editor-status').textContent='Náhled se nepodařilo složit: '+e.message;}
async function updateRules(){const token=beginUpdate('Načítám předlohu páru…');await sourceReferences();if(token===generation)return preview();}
async function start(){
  catalog=await json('/data/catalog.json');const requested=new URLSearchParams(location.search).get('id');$('#target-house').value=houses.includes(requested)?requested:'house-0';
  $('#target-house').onchange=()=>selectHouse().catch(fail);$('#target-state').onchange=()=>selectState().catch(fail);
  for(let i=0;i<2;i++)for(const suffix of ['house','from','to'])$('#pair'+(i+1)+'-'+suffix).onchange=()=>{$('#reference-pair').value=String(i);if($('#compose-mode').value==='original')$('#compose-mode').value='facades';scopeControls();updateRules().catch(fail);};
  $('#pair2-enabled').onchange=()=>{pairControls();updateRules().catch(fail);};$('#reference-pair').onchange=()=>updateRules().catch(fail);$('#source-sprite').onchange=()=>loadReference().catch(fail);$('#compose-mode').onchange=()=>{scopeControls();preview().catch(fail);};$('#show-segments').onchange=pictures;
  function pick(q){$('#pair'+(Number($('#reference-pair').value)+1)+'-from').value=String(q);if($('#compose-mode').value==='original')$('#compose-mode').value='facades';scopeControls();preview().catch(fail);}
  for(const b of document.querySelectorAll('[data-segment]'))b.onclick=()=>pick(Number(b.dataset.segment));
  $('#source-canvas').onclick=e=>{if($('#compose-mode').value==='facades')return;const r=e.currentTarget.getBoundingClientRect();pick(screenSegment((e.clientX-r.left)*480/r.width,(e.clientY-r.top)*360/r.height,...sourceCentre));};
  $('#save-choice').onclick=async()=>{
    const id=$('#target-house').value,key=choiceKey(id,Number($('#target-state').value)),value=JSON.stringify(choice()),token=generation;
    $('#save-choice').disabled=true;
    try{
      const response=await fetch('/catalog-approvals.json');
      if(!response.ok)throw Error('Schválení se nepodařilo ověřit.');
      const {approved}=await response.json();
      if(token!==generation)return;
      if(approved.includes(id)){$('#save-status').textContent='Objekt je schválený. Pro úpravu ho odemkni v katalogu.';return;}
      localStorage.setItem(key,value);
      $('#save-status').textContent='Uloženo pro tento dům a stav. Použije se i v katalogu po obnovení.';
    }catch(e){if(token===generation)$('#save-status').textContent='Uložení se nezdařilo: '+e.message;}
    finally{if(token===generation)$('#save-choice').disabled=false;}
  };
  await selectHouse();
}
start().catch(fail);
