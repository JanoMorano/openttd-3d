// GPL-2.0-only. Review page for the REAL compiled tree packs. Every triangle and colour comes
// from trees-lodN.pack.json as the game reads it; nothing here invents or smooths a shape.
import {scene} from './lowpoly-render.js';
const $=s=>document.querySelector(s);
const srgb8=v=>v/255;
function toMesh(model,palette){
  const position=[],normal=[],colour=[],uv=[];
  for(const index of model.indices){
    const v=model.vertices[index],rgba=palette[v[6]].rgba;
    position.push(v[0],v[1],v[2]);normal.push(v[3],v[4],v[5]);
    colour.push(srgb8(rgba[0]),srgb8(rgba[1]),srgb8(rgba[2]));uv.push(0,0);
  }
  return {position,normal,colour,uv};
}
async function run(){
  const packs=[];
  for(let lod=0;lod<3;++lod)packs.push(await (await fetch('/preview-data/trees-lod'+lod+'.pack.json')).json());
  const surface=document.createElement('canvas');surface.width=520;surface.height=460;const view=scene(surface);
  const rows=$('#rows');let worst=0;
  for(const model of packs[0].models){
    const section=document.createElement('section');section.className='row';
    section.innerHTML='<h2>'+model.id.replace('_',' · ')+'</h2><div class="pair"></div>';
    rows.append(section);const pair=section.querySelector('.pair');
    for(let lod=0;lod<3;++lod){
      const m=packs[lod].models.find(x=>x.id===model.id),tris=m.indices.length/3;worst=Math.max(worst,tris);
      const figure=document.createElement('figure');
      figure.innerHTML='<canvas width="520" height="460"></canvas><figcaption>Úroveň detailu '+lod+' · '+tris+' trojúhelníků</figcaption>';
      pair.append(figure);
      const mesh=toMesh(m,packs[lod].palette),b=m.bounds;
      view.upload(mesh);
      view.draw({centre:[(b.min[0]+b.max[0])/2,b.min[1]+(b.max[1]-b.min[1])*.5,(b.min[2]+b.max[2])/2],
        radius:Math.max(b.max[0]-b.min[0],b.max[2]-b.min[2],b.max[1]-b.min[1])*.62,background:[.90,.91,.88]});
      figure.querySelector('canvas').getContext('2d').drawImage(surface,0,0);
    }
  }
  $('#status').textContent='Vykresleno '+packs[0].models.length+' stromů ve třech úrovních detailu. Nejvyšší počet trojúhelníků: '+worst+'.';
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message;console.error(e);});
