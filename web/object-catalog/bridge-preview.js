// GPL-2.0-only. Review page for the REAL in-game bridge geometry exported by the hidden Catch test.
// Normals are recomputed per triangle here because the terrain mesh packs them; positions and
// colours come straight from BuildVoxelStructures.
import {scene} from './lowpoly-render.js';
const $=s=>document.querySelector(s);
const srgb=v=>v<=.0031308?v*12.92:1.055*Math.pow(v,1/2.4)-.055;
function toMesh(item){
  const position=[],normal=[],colour=[],uv=[];
  for(const part of item.parts){
    for(let t=0;t<part.positions.length;t+=9){
      const a=part.positions.slice(t,t+3),b=part.positions.slice(t+3,t+6),c=part.positions.slice(t+6,t+9);
      const u=[b[0]-a[0],b[1]-a[1],b[2]-a[2]],v=[c[0]-a[0],c[1]-a[1],c[2]-a[2]];
      let n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
      const len=Math.hypot(n[0],n[1],n[2]);if(!len)continue;n=[n[0]/len,n[1]/len,n[2]/len];
      for(const p of [a,b,c]){position.push(p[0],p[1],p[2]);normal.push(n[0],n[1],n[2]);uv.push(0,0);}
      for(let k=0;k<3;k++){const o=t+k*3;colour.push(srgb(part.colours[o]/255),srgb(part.colours[o+1]/255),srgb(part.colours[o+2]/255));}
    }
  }
  return {position,normal,colour,uv};
}
function bounds(mesh){
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(let i=0;i<mesh.position.length;i+=3)for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],mesh.position[i+k]);hi[k]=Math.max(hi[k],mesh.position[i+k]);}
  return {lo,hi};
}
async function run(){
  const data=await (await fetch('/preview-data/bridge-preview.json')).json();
  const rows=$('#rows');
  const surface=document.createElement('canvas');surface.width=700;surface.height=420;const view=scene(surface);
  for(const item of data.items){
    const section=document.createElement('figure');section.className='cell';
    section.innerHTML='<h2>'+item.label+'</h2><canvas width="700" height="420"></canvas><figcaption>'+item.triangles+' trojúhelníků na celý most</figcaption>';
    rows.append(section);
    const mesh=toMesh(item),{lo,hi}=bounds(mesh);
    view.upload(mesh);
    view.draw({centre:[(lo[0]+hi[0])/2,lo[1]+(hi[1]-lo[1])*.45,(lo[2]+hi[2])/2],
      radius:Math.max(hi[0]-lo[0],hi[2]-lo[2],hi[1]-lo[1])*.58,background:[.92,.92,.90]});
    section.querySelector('canvas').getContext('2d').drawImage(surface,0,0);
  }
  $('#status').textContent='Vykresleno '+data.items.length+' rodin mostů ze skutečné herní geometrie.';
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message;console.error(e);});
