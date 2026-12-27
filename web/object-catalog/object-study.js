import {createRenderer} from './renderer.js';
const $=s=>document.querySelector(s),base='/proposal-data/',el=(tag,text)=>{const e=document.createElement(tag);if(text)e.textContent=text;return e;};
const json=async file=>{const r=await fetch(base+file);if(!r.ok)throw new Error('Data návrhu nejsou dostupná. Spusť compile-proposals.mjs podle README.');return r.json();};
const dialog=$('dialog');$('.close').onclick=()=>dialog.close();
function enlarge(item){const c=item.cloneNode(true);if(item instanceof HTMLCanvasElement)c.getContext('2d').drawImage(item,0,0);$('#enlarged').replaceChildren(c);dialog.showModal();}
async function start(){
  const id=new URLSearchParams(location.search).get('id'),index=await json('index.json'),item=index.rows.find(r=>r.id===id);if(!item)throw new Error('Neznámé ID objektu');
  const row=await json(item.file);$('#identity').textContent=row.id+' · '+['Temperate','Arctic','Tropic','Toyland'][row.climate];$('#name').textContent=row.name;document.title=row.name+' · návrh';
  const manual=row.status==='authored-object';
  const labels={'authored-object':'Ruční 3D návrh · UV textury','automatic-uv':'Automatický UV návrh · tvar původního modelu','needs-uv':'Čeká na přiřazení UV',proxy:'Pouze diagnostická náhrada · model čeká',absent:'Model chybí',empty:'Nativní prázdný stav',authored:'Individuální návrh'};
  $('#kind').textContent=labels[row.status]||row.status;$('#description').textContent=manual?row.description:row.status==='automatic-uv'?'Tento návrh používá objemovou geometrii původního exportu a automaticky vybrané materiálové výřezy. Projdeme jej a dopracujeme podle tvých připomínek.':row.status==='proxy'?'Současná hra používá diagnostickou náhradu. Vlastní model je potřeba dopracovat.':row.status==='empty'?'Nativní stav záměrně neobsahuje vlastní prostorový díl.':'Položka čeká na dopracování nebo přiřazení UV.';
  if(manual){$('.study-note').remove();if(row.variants.length===1)$('#variant').closest('label').style.display='none';}
  $('#manifest-link').href=base+item.file;
  if(row.status==='authored'){const link=el('a','Otevřít individuální 3D návrh');link.href=row.href;$('#status').replaceChildren(link);$('.study-controls').remove();return;}
  for(const s of row.sprites){const b=el('button'),image=el('img');b.className='sprite-button';const box=el('div');box.className='sprite-box';image.src='/data/'+s.file;image.alt='Sprite '+s.id;image.loading='lazy';image.style.width=s.width*2+'px';box.append(image);b.append(box,el('span','#'+s.id));b.onclick=()=>enlarge(image);$('#originals').append(b);}
  if(!row.variants.length){$('#status').textContent=row.status==='proxy'?'Vlastní 3D návrh ještě není vytvořený. Současná hra má pouze diagnostickou náhradu.':row.status==='empty'?'Tento nativní stav záměrně nemá prostorovou geometrii.':'Vlastní prostorový model ještě není vytvořený.';$('.study-controls').remove();$('.phase-detail h2').textContent='Stav návrhu';$('.study-note').textContent='Zde jsou původní podklady a stav přípravy. Hotový 3D návrh této položky se nevytváří z diagnostické náhrady.';$('#model-link').hidden=true;$('#atlas-link').hidden=true;return;}
  for(const [i,v] of row.variants.entries()){const o=el('option',v.label);o.value=i;$('#variant').append(o);}
  const draw=createRenderer();let generation=0;
  async function preview(){const token=++generation,v=row.variants[Number($('#variant').value)];$('#texture').disabled=!v.texture_file;if(!v.texture_file)$('#texture').checked=false;$('#status').textContent='Načítám návrh…';const model=await json(v.file);let texture=null;
    if(v.texture_file&&$('#texture').checked){texture=new Image();texture.src=base+v.texture_file;await texture.decode();}if(token!==generation)return;
    $('#draft-views').replaceChildren();for(const yaw of [0,90,180,270]){const b=el('button'),canvas=el('canvas');b.className='view-button';b.setAttribute('aria-label','Zvětšit návrh '+yaw);canvas.width=480;canvas.height=360;draw({...model,texture},yaw,canvas,{geometryOnly:Boolean(v.texture_file&&!texture)});b.append(canvas,el('span',yaw+'°'));b.onclick=()=>enlarge(canvas);$('#draft-views').append(b);}
    $('#status').textContent=v.texture_file?(texture?(manual?'UV textura je načtená · čeká na posouzení.':'Automatický návrh · čeká na vizuální posouzení.'):'UV textura je vypnutá. Osvětlení zvýrazňuje tvar a hrany geometrie.'):'UV mapování zatím chybí. Zobrazuje se původní barevná geometrie.';
    $('#proof').textContent=v.patches.map(p=>'Sprite '+p.source_sprite+' · '+p.source_file+' · výřez ['+p.source_rect.join(', ')+'] · SHA-256 '+p.sha256).join('\n');$('#proof').style.whiteSpace='pre-wrap';
    $('#model-link').href=base+v.file;$('#atlas-link').hidden=!v.texture_file;if(v.texture_file)$('#atlas-link').href=base+v.texture_file;
  }
  $('#variant').onchange=()=>preview().catch(fail);$('#texture').onchange=()=>preview().catch(fail);await preview();
}
function fail(e){$('#status').textContent=e.message;}start().catch(fail);
