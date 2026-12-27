// GPL-2.0-only. Review page for the REAL in-game industry and rail facility geometry exported by
// the hidden Catch test. Every triangle and colour comes straight from the presenters.
import {scene} from './lowpoly-render.js';
const $=s=>document.querySelector(s);
const srgb=v=>v<=.0031308?v*12.92:1.055*Math.pow(v,1/2.4)-.055;
function toMesh(item){
  const position=[],normal=[],colour=[],uv=[];
  for(const part of item.parts){
    for(let i=0;i<part.positions.length;i+=3)position.push(part.positions[i],part.positions[i+1],part.positions[i+2]);
    for(let i=0;i<part.normals.length;i+=3)normal.push(part.normals[i],part.normals[i+1],part.normals[i+2]);
    for(let i=0;i<part.colours.length;i+=3)colour.push(srgb(part.colours[i]),srgb(part.colours[i+1]),srgb(part.colours[i+2]));
    for(let i=0;i<part.positions.length/3;i++)uv.push(0,0);
  }
  return {position,normal,colour,uv};
}
function bounds(mesh){
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(let i=0;i<mesh.position.length;i+=3)for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],mesh.position[i+k]);hi[k]=Math.max(hi[k],mesh.position[i+k]);}
  return {lo,hi};
}
async function run(){
  const data=await (await fetch('/preview-data/facility-preview.json')).json();
  const rows=$('#rows');
  const surface=document.createElement('canvas');surface.width=560;surface.height=460;const view=scene(surface);
  let worst=0;
  for(const item of data.items){
    const section=document.createElement('figure');section.className='cell';
    section.innerHTML='<h2>'+item.label+'</h2><canvas width="560" height="460"></canvas><figcaption>'+item.triangles+' trojúhelníků</figcaption>';
    rows.append(section);
    const mesh=toMesh(item),{lo,hi}=bounds(mesh);
    view.upload(mesh);
    view.draw({centre:[(lo[0]+hi[0])/2,lo[1]+(hi[1]-lo[1])*.45,(lo[2]+hi[2])/2],
      radius:Math.max(hi[0]-lo[0],hi[2]-lo[2],hi[1]-lo[1])*.70,background:[.92,.92,.90]});
    section.querySelector('canvas').getContext('2d').drawImage(surface,0,0);
    worst=Math.max(worst,item.triangles);
  }
  $('#status').textContent='Vykresleno '+data.items.length+' staveb ze skutečné herní geometrie. Nejvyšší počet trojúhelníků: '+worst+'.';
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message;console.error(e);});
