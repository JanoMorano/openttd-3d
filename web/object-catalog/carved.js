// GPL-2.0-only. Review page for the space-carved house studies. The pictures are the contact
// sheets reproject.mjs wrote while measuring, so nothing here is drawn by this page: left is the
// native sprite, middle is the model rendered under OpenTTD's own isometry, right is coverage.
const $=s=>document.querySelector(s);
const HOUSES=[0,1,2,3,4,5,6,7];
async function run(){
  const rows=$('#rows');let worst=1,count=0,perfect=0,heaviest=0;
  for(const house of HOUSES){
    let manifest,measured=null;
    try{manifest=await (await fetch(`/carved-data/study/house-${house}/manifest.json`)).json();}
    catch{continue;}
    // The number that decides is the one reproject.mjs wrote, not the one the carver reported.
    try{measured=await (await fetch(`/carved-data/m-${house}/reprojection.json`)).json();}catch{}
    const section=document.createElement('section');section.className='house';
    section.innerHTML=`<h2>house-${house}</h2><div class="phases"></div>`;
    rows.append(section);const phases=section.querySelector('.phases');
    for(const state of manifest.native){
      const sheet=`/carved-data/m-${house}/${state.file.replace('.json','')}-vs-${state.source_sprite}.png`;
      const figure=document.createElement('figure');
      const row=measured?.rows?.find(r=>r.model===state.file);
      const score=row?row.iou:state.silhouette_iou;
      const low=score<0.98;
      figure.innerHTML=`<img loading="lazy" src="${sheet}" alt="fáze ${state.state}">`+
        `<figcaption>Fáze ${state.state} · sprajt ${state.source_sprite} · terén ${state.ground_sprite}<br>`+
        `<b class="${low?'low':'ok'}">IoU ${score.toFixed(3)}</b>${row?'':' (neměřeno)'} · ${state.triangles} trojúhelníků`+
        (state.carve_step?` · krok ${state.carve_step.join('·')}`:'')+`</figcaption>`;
      phases.append(figure);
      worst=Math.min(worst,score);count++;
      if(score>=1)perfect++;
      heaviest=Math.max(heaviest,state.triangles);
    }
  }
  $('#status').textContent=`${count} fází z ${HOUSES.length} domů · nejhorší IoU ${worst.toFixed(3)} · `+
    `${perfect} přesně 1,000 · nejtěžší model ${heaviest} trojúhelníků z 5 000 · měřeno reproject.mjs`;
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message+' — běží server katalogu?';console.error(e);});
