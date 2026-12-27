// GPL-2.0-only. Review page for the REAL in-game town geometry exported by the hidden Catch test.
// Nothing here invents shapes or colours: every triangle and colour comes from BuildVoxelTowns.
import {scene} from './lowpoly-render.js';
const FAMILIES=['TallOffice','Office','SmallFlats','Church','LargeOffice','TownHouses','Hotel','Statue','Fountain','Park','ShopsOffices','ModernOffice','Warehouse','Stadium','OldHouses','Cottages','Houses','Flats','Theater','Offices','Cinema','ShoppingMall','Igloo','Tepees','Teapot','PiggyBank'];
const $=s=>document.querySelector(s);
const srgb=v=>v<=.0031308?v*12.92:1.055*Math.pow(v,1/2.4)-.055;
function toMesh(house){
  const position=[],normal=[],colour=[],uv=[];
  for(const part of house.parts){
    for(let i=0;i<part.positions.length;i+=3)position.push(part.positions[i],part.positions[i+1],part.positions[i+2]);
    for(let i=0;i<part.normals.length;i+=3)normal.push(part.normals[i],part.normals[i+1],part.normals[i+2]);
    // The game stores linear colours; convert back to sRGB so the preview shows what a screen would.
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
  const data=await (await fetch('/preview-data/town-preview.json')).json();
  const rows=$('#rows'),filter=$('#family');
  const surface=document.createElement('canvas');surface.width=430;surface.height=360;const view=scene(surface);
  let worst=0;
  const families=new Set();
  for(const house of data.houses){
    families.add(house.family);
    const cell=document.createElement('figure');cell.className='cell';cell.dataset.family=house.family;
    cell.innerHTML='<h2>house-'+house.id+' · '+FAMILIES[house.family]+'</h2><canvas width="430" height="360"></canvas>'+
      '<figcaption>'+house.width+'×'+house.length+' políčko · '+house.triangles+' trojúhelníků</figcaption>';
    rows.append(cell);
    const mesh=toMesh(house),{lo,hi}=bounds(mesh);
    view.upload(mesh);
    view.draw({centre:[(lo[0]+hi[0])/2,lo[1]+(hi[1]-lo[1])*.45,(lo[2]+hi[2])/2],
      radius:Math.max(hi[0]-lo[0],hi[2]-lo[2],hi[1]-lo[1])*.72,background:[.92,.92,.90]});
    // One shared WebGL context: browsers drop contexts long before a hundred canvases.
    cell.querySelector('canvas').getContext('2d').drawImage(surface,0,0);
    worst=Math.max(worst,house.triangles);
  }
  for(const id of [...families].sort((a,b)=>FAMILIES[a].localeCompare(FAMILIES[b]))){
    const option=document.createElement('option');option.value=String(id);option.textContent=FAMILIES[id];filter.append(option);
  }
  filter.addEventListener('change',()=>{
    for(const cell of rows.children)cell.hidden=filter.value!=='all' && cell.dataset.family!==filter.value;
  });
  $('#status').textContent='Vykresleno '+data.houses.length+' kořenových domů v hotovém stavu. Nejvyšší počet trojúhelníků včetně terénu: '+worst+' (limit 300).';
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message;console.error(e);});
