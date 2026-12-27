// GPL-2.0-only. The six native Oil Rig tiles, with no surrounding water-check tiles.
const ink=(sprite,...rect)=>({sprite,rect});
const box=(name,x0,y0,z0,x1,y1,z1)=>({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});
const beam=(name,from,to,width)=>({kind:'brace',name,from,to,width});
const ground=[[0,0],[16,0],[32,0],[0,16],[16,16],[32,16]].map(([x,z])=>[x,z,4061]);

const round=(name,x,z,bands,n=12)=>({kind:'loft',name,rings:bands.map(([y,r])=>
  Array.from({length:n},(_,i)=>[x+r*Math.cos(i*2*Math.PI/n),y,z+r*Math.sin(i*2*Math.PI/n)])),
});

const supports=[[11.12,10.48],[23.10,10.55],[11.15,23.34],[23.22,23.29]];
function columns(){
  return supports.map(([x,z],i)=>round(`column-${i}`,x,z,[[0,1.51],[14.5,1.43],[18.6,2.24],[21.4,2.36]],8));
}

function barriers(name,edges,y,height){
  return edges.flatMap(([x0,z0,x1,z1])=>{
    const steps=Math.ceil(Math.hypot(x1-x0,z1-z0)/3.3);
    const bar=beam(name,[x0,y+height,z0],[x1,y+height,z1],.17);
    return [bar,...Array.from({length:steps+1},(_,i)=>{
      const t=i/steps,x=x0+(x1-x0)*t,z=z0+(z1-z0)*t;
      return beam(name,[x,y,z],[x,y+height,z],.15);
    })];
  });
}

function scaffold(){
  const parts=[...columns(),box('lower-deck',8,20.6,7,30.5,22.0,27.7),
    box('deck',8,35.65,7,32.4,37.25,28.7),box('deck',30.5,35.65,9,38.4,37.25,23.6)];
  const edges=[[8,7,32.4,7],[32.4,7,32.4,9],[32.4,9,38.4,9],[38.4,9,38.4,23.6],
    [38.4,23.6,32.4,23.6],[32.4,23.6,32.4,28.7],[32.4,28.7,8,28.7],[8,28.7,8,7]];
  parts.push(...barriers('railing',edges,37.2,2.7));
  for(const [x0,z0,x1,z1] of [[8,7,32.4,7],[8,27.7,30.5,27.7],[8,7,8,27.7],[30.5,7,30.5,27.7]]){
    const bays=Math.ceil(Math.hypot(x1-x0,z1-z0)/4.3);
    for(let i=0;i<bays;i++){
      const a=i/bays,b=(i+1)/bays;
      const p=[x0+(x1-x0)*a,22,z0+(z1-z0)*a];
      const q=[x0+(x1-x0)*b,22,z0+(z1-z0)*b];
      parts.push(beam('yellow-bracing',p,[q[0],35.9,q[2]],.36),beam('yellow-bracing',q,[p[0],35.9,p[2]],.36));
    }
  }
  return parts;
}

function crane(x,z,bottom,height){
  const high=bottom+height;
  const corners=[[-.8,-.64],[.8,-.64],[.8,.64],[-.8,.64]];
  const parts=corners.map(([dx,dz])=>beam('crane',[x+dx,bottom,z+dz],[x+dx,high,z+dz],.26));
  for(let i=0;i<6;i++)for(const [j,[dx,dz]] of corners.entries()){
    const [ex,ez]=corners[(j+1)%corners.length],y=bottom+i*height/6;
    parts.push(beam('crane',[x+dx,y,z+dz],[x+ex,y+height/6,z+ez],.14));
  }
  parts.push(beam('crane-arm',[x-4,high+2,z],[x+10.5,high-1.6,z],.54),
    beam('crane-arm',[x-3,high,z],[x+10.5,high-1.6,z],.31),
    beam('cable',[x+10.15,high-1.7,z],[x+10.15,bottom+3,z],.16),
    box('hook',x+9.75,bottom+2,z-.38,x+10.57,bottom+4,z+.38));
  return parts;
}

function helipad(){
  const x=8.08,z=30.91;
  const parts=[round('helipad',x,z,[[51.8,5.51],[52.6,6.42],[54,6.53]],24),
    box('walkway',9.4,52.4,26.4,15.2,53.8,30.5)];
  for(let i=0;i<20;i++){
    const a=2*Math.PI*i/20,b=2*Math.PI*(i+1)/20;
    parts.push(beam('pad-ring',[x+4.87*Math.cos(a),54.12,z+4.87*Math.sin(a)],
      [x+4.87*Math.cos(b),54.12,z+4.87*Math.sin(b)],.12));
    if(i===18||i===19||i===0||i===1)continue;
    const rim=[x+6.40*Math.cos(a),z+6.40*Math.sin(a)],next=[x+6.40*Math.cos(b),z+6.40*Math.sin(b)];
    parts.push(beam('pad-railing',[rim[0],55.55,rim[1]],[next[0],55.55,next[1]],.085));
    if(i%2===0)parts.push(beam('pad-railing',[rim[0],54,rim[1]],[rim[0],55.55,rim[1]],.082));
  }
  for(const dx of [-1.03,1.03])parts.push(box('pad-mark',x+dx-.16,54.015,z-1.66,x+dx+.16,54.07,z+1.66));
  parts.push(box('pad-mark',x-1.05,54.015,z-.17,x+1.05,54.07,z+.17));
  return parts;
}

function finished(){
  const parts=[...scaffold(),...helipad(),
    box('living-quarters',12.1,37.1,18.75,28.4,58.8,28.65),
    box('roof',11.85,58.8,18.5,28.62,60.1,28.86),
    box('service-tower',23.5,37.25,5.35,30.62,65.6,11.44),
    box('service-roof',23.4,65.6,5.27,30.65,66.4,11.57),
    box('control-room',11.7,37.1,10.2,17.4,54.4,17.8),
    box('control-roof',11.6,54.4,10.1,17.5,55.25,17.9),
    box('derrick',20.02,36.8,12.85,21.03,85.4,13.69),
    box('derrick-top',19.12,82.0,11.98,21.94,97.3,14.58),
    beam('antenna',[20.47,96.8,13.35],[20.47,103.3,13.35],.16),
    ...crane(21.3,15.6,37.2,34.4),
    beam('flare-boom',[14.4,53.1,12.6],[2.12,84.6,13.9],.48),
    beam('flare-boom',[12.1,53.1,12.5],[2.12,84.6,13.9],.34),
    round('flare',2.12,13.9,[[84.4,.29],[87.41,1.18],[90.2,.72],[93.14,.20]],7),
  ];
  for(const x of [18.1,22.9]){
    for(const z of [11.77,14.8])parts.push(beam('yellow-bracing',[x,37,z],[20.49,83.5,13.35],.37));
  }
  for(const height of [41,46.6,52.2]){
    for(let i=0;i<7;i++)for(const z of [18.73,28.64]){
      const x=12.95+i*2.15;
      parts.push(box('windows',x,height,z-.04,x+.88,height+.92,z+.04));
    }
    for(let i=0;i<4;i++)for(const x of [12.10,28.40]){
      const z=19.75+i*2.12;
      parts.push(box('windows',x-.04,height,z,x+.04,height+.92,z+.84));
    }
  }
  return parts;
}

function paintComplete(name,[,y]){
  if(name.startsWith('column-'))return ink(2097,28,101,2,5);
  if(name==='helipad'||name==='walkway')return ink(2096,10,11,7,3);
  if(name==='pad-ring')return ink(2096,9,8,2,1);
  if(name==='pad-railing')return ink(2096,0,9,1,1);
  if(name==='yellow-bracing'||name==='hook')return ink(2098,13,92,1,1);
  if(name==='pad-mark'||name==='roof'||name==='service-roof')return ink(2097,7,45,12,8);
  if(name==='living-quarters')return ink(2097,8,42,8,4);
  if(name==='windows')return ink(2097,3,58,4,1);
  if(name.startsWith('service-'))return ink(2098,20,36,9,13);
  if(name.startsWith('control-'))return ink(2097,21,30,7,9);
  if(name==='crane'||name==='crane-arm'||name==='flare-boom'||name==='railing')return ink(2097,15,16,5,7);
  if(name==='flare')return ink(2097,5,8,3,7);
  if(name.startsWith('derrick')||name==='antenna')return ink(2098,11,15,5,12);
  return y>.45?ink(2098,20,64,7,8):ink(2098,27,73,6,9);
}

function paintBuilding(name,[,y]){
  if(name.startsWith('column-'))return ink(2101,27,66,4,7);
  if(name==='crane'||name==='crane-arm'||name==='railing')return ink(2102,16,15,4,8);
  if(name==='yellow-bracing'||name==='hook')return ink(2102,36,46,5,8);
  return y>.45?ink(2102,15,39,9,7):ink(2101,20,49,9,6);
}

export const OIL_RIG_TRACE={
  category:1,name:'Ropná plošina',materialGround:ground,
  description:'Šest vodních dlaždic podle nativního půdorysu. Postup stavby začíná čtyřmi piloty a pokračuje nosníky a jeřábem. Hotový stav přidává ubytovací blok, těžní věž, hořák a heliport ve výšce 54. Odvrácené stěny používají výřezy z původních průmyslových spritů.',
  frames:[
    {label:'4 · Hotovo',sources:[4061,2096,2097,2098,2099],parts:finished,material:paintComplete},
    {label:'1 · Piloty',sources:[4061,2103,2104,2105],parts:columns,material:()=>ink(2104,27,35,4,7)},
    {label:'2–3 · Paluba ve výstavbě',sources:[4061,2100,2101,2102],
      parts:()=>[...scaffold(),...crane(21,14.2,37.2,36)],material:paintBuilding},
  ],
};

// Keep the parent's coordinates so adjoining decks, walkways and braces match.
function oilRigPartOwner(part,stage){
  const {name}=part;
  if(name.startsWith('column-'))return name==='column-0'||name==='column-2'?27:28;
  if(name==='helipad'||name==='walkway'||name.startsWith('pad-'))return 26;
  if(name==='living-quarters'||name==='roof'||name==='windows'||name.startsWith('flare'))return 27;
  if(name==='lower-deck'||name==='deck')return part.x0<30?27:28;
  if(name==='railing'||name==='yellow-bracing'){
    const x=(part.from[0]+part.to[0])/2,z=(part.from[2]+part.to[2])/2;
    if(stage===2&&x<8.15&&z>22)return 26;
    return x<18.4?27:28;
  }
  return 28;
}

const waterOnly={label:'Vodní plocha',sources:[4061],materialGround:[[0,0,4061]],parts:()=>[],
  material:()=>ink(4061,0,0,1,1)};
const scopes={
  26:{title:'heliport',ground:[0,16],sprites:[2096,2103,2100]},
  27:{title:'ubytování a paluba',ground:[16,16],sprites:[2097,2104,2101]},
  28:{title:'těžní věž a jeřáb',ground:[16,0],sprites:[2098,2105,2102]},
};
export const OIL_RIG_TILE_TRACES={
  'industry-tile-24':{category:1,name:'Ropná plošina · vodní díl 24',
    description:'Nativní dlaždice 24 má jen vodní hladinu 4061.',frames:[waterOnly]},
  'industry-tile-25':{category:1,name:'Ropná plošina · vodní díl 25',
    description:'Nativní dlaždice 25 má vodní hladinu 4061 a průhledný odkaz na sprite 2099.',
    frames:[{...waterOnly,sources:[4061,2099]}]},
};
for(const [id,{title,ground,sprites}] of Object.entries(scopes)){
  const number=Number(id);
  OIL_RIG_TILE_TRACES[`industry-tile-${id}`]={
    category:1,name:`Ropná plošina · ${title}`,fixedPreview:true,
    description:'Část stávající ropné plošiny ve stejných souřadnicích a se stejnými UV jako v úplné sestavě. Díl používá odpovídající zdrojové sprity jednotlivých stavebních stavů.',
    extraSprites:[...new Set(OIL_RIG_TRACE.frames.flatMap(frame=>frame.sources))],
    frames:OIL_RIG_TRACE.frames.map((frame,stage)=>({
      ...frame,materialGround:[[...ground,4061]],sources:[...new Set([4061,sprites[stage],...frame.sources])],
      parts:()=>frame.parts().filter(part=>oilRigPartOwner(part,stage)===number),
    })),
  };
}
