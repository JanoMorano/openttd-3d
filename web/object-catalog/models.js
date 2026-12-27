// GPL-2.0-only. Review hub: one thumbnail and the real counts for every family of in-game models.
// Nothing here invents geometry; each section reads the same dump its own page reads.
import {scene} from './lowpoly-render.js';
const $=s=>document.querySelector(s);
const srgb=v=>v<=.0031308?v*12.92:1.055*Math.pow(v,1/2.4)-.055;

const FAMILIES=['TallOffice','Office','SmallFlats','Church','LargeOffice','TownHouses','Hotel','Statue','Fountain','Park','ShopsOffices','ModernOffice','Warehouse','Stadium','OldHouses','Cottages','Houses','Flats','Theater','Offices','Cinema','ShoppingMall','Igloo','Tepees','Teapot','PiggyBank'];

/** Parts carrying linear float colours and real normals: the town, facility and object dumps. */
function fromParts(item){
  const position=[],normal=[],colour=[],uv=[];
  for(const part of item.parts){
    for(let i=0;i<part.positions.length;i+=3)position.push(part.positions[i],part.positions[i+1],part.positions[i+2]);
    for(let i=0;i<part.normals.length;i+=3)normal.push(part.normals[i],part.normals[i+1],part.normals[i+2]);
    for(let i=0;i<part.colours.length;i+=3)colour.push(srgb(part.colours[i]),srgb(part.colours[i+1]),srgb(part.colours[i+2]));
    for(let i=0;i<part.positions.length/3;i++)uv.push(0,0);
  }
  return {position,normal,colour,uv};
}
/** The bridge dump packs linear bytes and no normals, so the normal comes from the triangle. */
function fromBridge(item){
  const position=[],normal=[],colour=[],uv=[];
  for(const part of item.parts)for(let t=0;t<part.positions.length;t+=9){
    const a=part.positions.slice(t,t+3),b=part.positions.slice(t+3,t+6),c=part.positions.slice(t+6,t+9);
    const u=[b[0]-a[0],b[1]-a[1],b[2]-a[2]],v=[c[0]-a[0],c[1]-a[1],c[2]-a[2]];
    let n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
    const len=Math.hypot(n[0],n[1],n[2]);if(!len)continue;n=[n[0]/len,n[1]/len,n[2]/len];
    for(const p of [a,b,c]){position.push(p[0],p[1],p[2]);normal.push(n[0],n[1],n[2]);uv.push(0,0);}
    for(let k=0;k<3;k++){const o=t+k*3;colour.push(srgb(part.colours[o]/255),srgb(part.colours[o+1]/255),srgb(part.colours[o+2]/255));}
  }
  return {position,normal,colour,uv};
}
/** A compiled tree pack: indexed vertices with a palette of plain sRGB bytes. */
function fromPack(model,palette){
  const position=[],normal=[],colour=[],uv=[];
  for(const index of model.indices){
    const v=model.vertices[index],rgba=palette[v[6]].rgba;
    position.push(v[0],v[1],v[2]);normal.push(v[3],v[4],v[5]);
    colour.push(rgba[0]/255,rgba[1]/255,rgba[2]/255);uv.push(0,0);
  }
  return {position,normal,colour,uv};
}
function bounds(mesh){
  const lo=[Infinity,Infinity,Infinity],hi=[-Infinity,-Infinity,-Infinity];
  for(let i=0;i<mesh.position.length;i+=3)for(let k=0;k<3;k++){lo[k]=Math.min(lo[k],mesh.position[i+k]);hi[k]=Math.max(hi[k],mesh.position[i+k]);}
  return {lo,hi};
}
const read=async name=>(await fetch('/preview-data/'+name)).json();

async function build(){
  const [towns,facilities,bridges,objects,trees]=await Promise.all(
    ['town-preview.json','facility-preview.json','bridge-preview.json','object-preview.json','trees-lod0.pack.json'].map(read));

  const houses=towns.houses;
  const sections=[
    {href:'town-preview.html',title:'Domy ve hře',
     note:'Každý kořenový dům v hotovém stavu, tak jak ho staví BuildVoxelTowns. Barvy stěn a střech jsou odebrané z pixelů OpenGFX.',
     count:houses.length,unit:'domů',worst:Math.max(...houses.map(h=>h.triangles)),
     mesh:()=>fromParts(houses.find(h=>h.id===24)||houses[0]),
     sub:[...new Set(houses.map(h=>FAMILIES[h.family]))].length+' rodin'},
    {href:'tree-preview.html',title:'Stromy',
     note:'Zkompilované balíky trees-lod0/1/2. Koruna listnáče je dvacetistěn, jehličnan kužel, kmen tenký hranol.',
     count:trees.models.length,unit:'modelů × 3 úrovně detailu',
     worst:Math.max(...trees.models.map(m=>m.indices.length/3)),
     mesh:()=>fromPack(trees.models.find(m=>m.id==='broadleaf_alive'),trees.palette),sub:'5 rodin, živé i mrtvé'},
    {href:'facility-preview.html',title:'Průmysl a stanice',
     note:'Průmyslové dlaždice, kolejové depo, nástupiště a výhybna z BuildVoxelIndustries a BuildVoxelRailFacilities.',
     count:facilities.items.length,unit:'ukázek',worst:Math.max(...facilities.items.map(i=>i.triangles)),
     mesh:()=>fromParts(facilities.items.find(i=>i.label.includes('Water supply'))||facilities.items[0]),sub:'175 dlaždic v kódu'},
    {href:'bridge-preview.html',title:'Mosty',
     note:'Sedm rodin na šestipolovém mostě. Zavěšený most má parabolické lano přes celé pole.',
     count:bridges.items.length,unit:'rodin',worst:Math.max(...bridges.items.map(i=>i.triangles)),
     mesh:()=>fromBridge(bridges.items.find(i=>i.label==='suspension')||bridges.items[0]),sub:'13 typů v tabulce hry'},
    {href:'object-preview.html',title:'Objekty a zastávky',
     note:'Vysílač, maják, socha, pozemek, ústředí a silniční depo se zastávkami. Maják si drží textury, proto zůstal hranatý.',
     count:objects.items.length,unit:'staveb',worst:Math.max(...objects.items.map(i=>i.triangles)),
     mesh:()=>fromParts(objects.items.find(i=>i.label==='maják')||objects.items[0]),sub:'5 objektů + 4 zastávky'},
  ];

  const surface=document.createElement('canvas');surface.width=560;surface.height=400;const view=scene(surface);
  const grid=$('#grid');
  for(const section of sections){
    const card=document.createElement('a');card.className='card';card.href=section.href;
    card.innerHTML='<canvas width="560" height="400"></canvas>'+
      '<div class="meta"><h2>'+section.title+'</h2><p>'+section.note+'</p>'+
      '<p class="numbers"><strong>'+section.count+'</strong> '+section.unit+' · '+section.sub+
      ' · nejvýš '+section.worst+' trojúhelníků</p></div>';
    grid.append(card);
    const mesh=section.mesh(),{lo,hi}=bounds(mesh);
    view.upload(mesh);
    view.draw({centre:[(lo[0]+hi[0])/2,lo[1]+(hi[1]-lo[1])*.45,(lo[2]+hi[2])/2],
      radius:Math.max(hi[0]-lo[0],hi[2]-lo[2],hi[1]-lo[1])*.62,background:[.93,.93,.91]});
    card.querySelector('canvas').getContext('2d').drawImage(surface,0,0);
  }
  const total=sections.reduce((n,s)=>n+s.count,0);
  $('#status').textContent='Načteno '+total+' modelů z pěti výpisů skutečné herní geometrie.';
}
build().catch(e=>{$('#status').textContent='Chyba: '+e.message+' — běží server katalogu a proběhl výpis `openttd_test "[.world3d-lowpoly-preview]"`?';console.error(e);});
