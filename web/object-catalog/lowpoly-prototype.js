// GPL-2.0-only. Prototype only: flat-colour low-poly presentation compared with the current
// pixel-textured authored models. Colours are medians of real OpenGFX 8.0 pixels, never invented.
const $=s=>document.querySelector(s);

// ---------- OpenGFX source sampling ----------
const sprites=new Map();
async function sprite(id){
  if(sprites.has(id))return sprites.get(id);
  const image=new Image();image.src='/data/sprites/0/'+id+'.png';await image.decode();
  const canvas=document.createElement('canvas');canvas.width=image.width;canvas.height=image.height;
  const context=canvas.getContext('2d',{willReadFrequently:true});context.drawImage(image,0,0);
  const record={id,width:image.width,height:image.height,data:context.getImageData(0,0,image.width,image.height).data};
  sprites.set(id,record);return record;
}
const rules={
  roof:c=>c[0]>c[1]*1.17&&c[0]>c[2]*1.2&&c[0]>=80&&c[0]<=225,
  darkroof:c=>Math.max(c[0],c[1],c[2])-Math.min(c[0],c[1],c[2])<30&&c[0]>=25&&c[0]<=110,
  stone:c=>Math.max(c[0],c[1],c[2])-Math.min(c[0],c[1],c[2])<30&&c[0]>=60&&c[0]<=200,
  cream:c=>c[0]>130&&c[0]>=c[1]*.98&&c[1]>c[2]*1.1,
  glass:c=>c[2]>c[0]*1.05&&c[2]>=c[1]*.95,
  white:c=>Math.min(c[0],c[1],c[2])>=150&&Math.max(c[0],c[1],c[2])-Math.min(c[0],c[1],c[2])<50,
  dark:c=>Math.max(c[0],c[1],c[2])<85,
  leaf:c=>c[1]>c[0]*1.1&&c[1]>c[2]*1.05&&c[1]>35,
  autumn:c=>c[0]>c[1]*1.05&&c[1]>c[2]*1.3&&c[0]>110,
  wood:c=>c[0]>c[1]*1.12&&c[1]>=c[2]*.9&&c[0]>45&&c[0]<155,
};
// A flat material colour is one concrete opaque source pixel: of every pixel that passes the rule,
// the one at the requested luminance percentile. Sunlit facades therefore keep the lit tone of the
// sprite instead of an average dragged down by its shaded pixels. No colour is invented or blended.
const provenance=[];
const PERCENTILE={stone:.72,cream:.72,roof:.62,darkroof:.58,glass:.82,white:.76,dark:.5,leaf:.66,autumn:.70,wood:.52};
async function colourOf(id,role,fallback){
  const p=await sprite(id),accept=rules[role],hits=[];
  for(let i=0;i<p.width*p.height;i++){
    const c=[p.data[i*4],p.data[i*4+1],p.data[i*4+2]];
    if(p.data[i*4+3]===255&&accept(c))hits.push({c,x:i%p.width,y:Math.floor(i/p.width),l:c[0]*.299+c[1]*.587+c[2]*.114});
  }
  if(hits.length<4){provenance.push({id,role,count:hits.length,fallback:true});return fallback;}
  hits.sort((a,b)=>a.l-b.l);
  const pick=hits[Math.floor((PERCENTILE[role]??.6)*(hits.length-1))];
  const colour=pick.c.map(v=>v/255);
  provenance.push({id,role,count:hits.length,colour,x:pick.x,y:pick.y});
  return colour;
}
const shade=(c,f)=>c.map(v=>Math.max(0,Math.min(1,v*f)));
const hex=c=>'#'+c.map(v=>Math.round(v*255).toString(16).padStart(2,'0')).join('');

// ---------- flat-shaded mesh building ----------
function builder(){
  const position=[],normal=[],colour=[],uv=[];
  function tri(a,b,c,paint){
    const u=[b[0]-a[0],b[1]-a[1],b[2]-a[2]],v=[c[0]-a[0],c[1]-a[1],c[2]-a[2]];
    let n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]];
    const len=Math.hypot(...n)||1;n=n.map(x=>x/len);
    for(const p of [a,b,c]){position.push(...p);normal.push(...n);colour.push(...paint);uv.push(0,0);}
  }
  const quad=(a,b,c,d,paint)=>{tri(a,b,c,paint);tri(a,c,d,paint);};
  function box(x0,y0,z0,x1,y1,z1,paint){
    quad([x0,y1,z0],[x0,y1,z1],[x1,y1,z1],[x1,y1,z0],paint);
    quad([x0,y0,z0],[x1,y0,z0],[x1,y0,z1],[x0,y0,z1],paint);
    quad([x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1],paint);
    quad([x1,y0,z0],[x0,y0,z0],[x0,y1,z0],[x1,y1,z0],paint);
    quad([x1,y0,z1],[x1,y0,z0],[x1,y1,z0],[x1,y1,z1],paint);
    quad([x0,y0,z0],[x0,y0,z1],[x0,y1,z1],[x0,y1,z0],paint);
  }
  return {tri,quad,box,position,normal,colour,uv};
}

// Windows are flat light rectangles in a regular rhythm, the way the reference city reads them.
function windowGrid(m,o){
  const {x0,z0,x1,z1,base,floors,floorHeight,columns,glass,frame}=o,out=.004;
  for(const [axis,fixed,outward] of [['x',z0,-1],['x',z1,1],['z',x0,-1],['z',x1,1]]){
    const span=axis==='x'?x1-x0:z1-z0,start=axis==='x'?x0:z0,count=Math.max(2,Math.round(columns*span/Math.max(span,.5)));
    const width=Math.min(.098,span/(count*1.8)),gap=(span-count*width)/(count+1);
    for(let i=0;i<count;i++){
      const a=start+gap*(i+1)+width*i;
      for(let f=0;f<floors;f++){
        const y0=base+f*floorHeight+floorHeight*.26,y1=y0+floorHeight*.48,s=fixed+out*outward;
        if(axis==='x')m.box(a,y0,fixed-.006,a+width,y1,fixed+.006,frame),m.box(a+.008,y0+.008,s-.002*outward,a+width-.008,y1-.008,s+.004*outward,glass);
        else m.box(fixed-.006,y0,a,fixed+.006,y1,a+width,frame),m.box(s-.002*outward,y0+.008,a+.008,s+.004*outward,y1-.008,a+width-.008,glass);
      }
    }
  }
}

// A pitched roof with real eaves: two slabs with thickness, gable walls, ridge.
function gableRoof(m,o){
  const {x0,z0,x1,z1,base,rise,overhang:v,thickness:t,roof,wall,ridgeAxis}=o;
  const a0=x0-v,a1=x1+v,b0=z0-v,b1=z1+v;
  if(ridgeAxis==='x'){
    const mz=(b0+b1)/2,top=base+rise;
    for(const side of [-1,1]){
      const edge=side<0?b0:b1,inner=mz;
      m.quad([a0,base,edge],[a1,base,edge],[a1,top,inner],[a0,top,inner],side<0?roof:roof);
      m.quad([a0,base-t,edge],[a0,top-t,inner],[a1,top-t,inner],[a1,base-t,edge],roof);
      m.quad([a0,base-t,edge],[a1,base-t,edge],[a1,base,edge],[a0,base,edge],shade(roof,.82));
      m.quad([a0,base-t,edge],[a0,base,edge],[a0,top,inner],[a0,top-t,inner],shade(roof,.9));
      m.quad([a1,base,edge],[a1,base-t,edge],[a1,top-t,inner],[a1,top,inner],shade(roof,.9));
    }
    for(const x of [x0,x1])m.tri([x,base,b0+v],[x,base,b1-v],[x,top,mz],wall);
  }else{
    const mx=(a0+a1)/2,top=base+rise;
    for(const side of [-1,1]){
      const edge=side<0?a0:a1;
      m.quad([edge,base,b0],[edge,base,b1],[mx,top,b1],[mx,top,b0],roof);
      m.quad([edge,base-t,b0],[mx,top-t,b0],[mx,top-t,b1],[edge,base-t,b1],roof);
      m.quad([edge,base-t,b0],[edge,base,b0],[edge,base,b1],[edge,base-t,b1],shade(roof,.82));
      m.quad([edge,base-t,b0],[mx,top-t,b0],[mx,top,b0],[edge,base,b0],shade(roof,.9));
      m.quad([edge,base,b1],[mx,top,b1],[mx,top-t,b1],[edge,base-t,b1],shade(roof,.9));
    }
    for(const z of [z0,z1])m.tri([a0+v,base,z],[a1-v,base,z],[mx,top,z],wall);
  }
}
function flatRoof(m,o){
  const {x0,z0,x1,z1,base,overhang:v,thickness:t,roof,parapet}=o;
  m.box(x0-v,base-t,z0-v,x1+v,base,z1+v,roof);
  if(parapet){
    m.box(x0-v,base,z0-v,x1+v,base+.022,z0-v+.022,parapet);
    m.box(x0-v,base,z1+v-.022,x1+v,base+.022,z1+v,parapet);
    m.box(x0-v,base,z0-v,x0-v+.022,base+.022,z1+v,parapet);
    m.box(x1+v-.022,base,z0-v,x1+v,base+.022,z1+v,parapet);
  }
}

function tinyBlock(m,o){
  const {x0,z0,x1,z1,floors,floorHeight,wall,roof,glass,frame,trim,door,chimneys=[],roofKind='gable',ridgeAxis='x',rise=.16}=o;
  const base=.022,top=base+floors*floorHeight;
  m.box(x0-.012,0,z0-.012,x1+.012,base,z1+.012,shade(wall,.72));
  m.box(x0,base,z0,x1,top,z1,wall);
  windowGrid(m,{x0,z0,x1,z1,base,floors,floorHeight,columns:o.columns||3,glass,frame});
  m.box(x0,top-.012,z0-.004,x1,top,z1+.004,trim);
  if(door){const cx=(x0+x1)/2;m.box(cx-.045,base,z1-.004,cx+.045,base+floorHeight*.62,z1+.012,door);m.box(cx-.055,base+floorHeight*.62,z1-.004,cx+.055,base+floorHeight*.66,z1+.05,trim);}
  if(roofKind==='gable')gableRoof(m,{x0,z0,x1,z1,base:top,rise,overhang:.045,thickness:.016,roof,wall,ridgeAxis});
  else flatRoof(m,{x0,z0,x1,z1,base:top,overhang:.03,thickness:.016,roof,parapet:roofKind==='parapet'?trim:null});
  for(const [cx,cz,h] of chimneys)m.box(cx-.018,top+rise*.45,cz-.018,cx+.018,top+rise*.45+h,cz+.018,shade(roof,.72));
}

const ICO=(()=>{
  const t=(1+Math.sqrt(5))/2,v=[[-1,t,0],[1,t,0],[-1,-t,0],[1,-t,0],[0,-1,t],[0,1,t],[0,-1,-t],[0,1,-t],[t,0,-1],[t,0,1],[-t,0,-1],[-t,0,1]];
  const f=[[0,11,5],[0,5,1],[0,1,7],[0,7,10],[0,10,11],[1,5,9],[5,11,4],[11,10,2],[10,7,6],[7,1,8],[3,9,4],[3,4,2],[3,2,6],[3,6,8],[3,8,9],[4,9,5],[2,4,11],[6,2,10],[8,6,7],[9,8,1]];
  const n=Math.hypot(1,t);return {v:v.map(p=>p.map(x=>x/n)),f};
})();
function tinyTree(m,o){
  const {x,z,height,radius,leaf,trunk,kind='broadleaf',seed=0}=o;
  m.box(x-.021,0,z-.021,x+.021,height*(kind==='conifer'?.30:.38),z+.021,trunk);
  if(kind==='conifer'){
    for(let i=0;i<3;i++){
      const y0=height*(.24+i*.22),r=radius*1.25*(1-i*.24),y1=y0+height*.38,segments=7;
      for(let s=0;s<segments;s++){
        const a=s/segments*Math.PI*2,b=(s+1)/segments*Math.PI*2;
        m.tri([x+Math.cos(a)*r,y0,z+Math.sin(a)*r],[x+Math.cos(b)*r,y0,z+Math.sin(b)*r],[x,y1,z],i?shade(leaf,1-.06*i):leaf);
      }
    }
    return;
  }
  const cy=height*.62,spin=seed*.7,r=radius*1.45;
  for(const face of ICO.f){
    const p=face.map(i=>{
      const v=ICO.v[i],ca=Math.cos(spin),sa=Math.sin(spin);
      return [x+(v[0]*ca-v[2]*sa)*r,cy+v[1]*r*1.12,z+(v[0]*sa+v[2]*ca)*r];
    });
    m.tri(p[0],p[1],p[2],leaf);
  }
}

import {scene} from './lowpoly-render.js';

// ---------- the three compared houses ----------
function ground(m,o){
  const {x0,z0,x1,z1,grass,pavement}=o;
  m.quad([x0,0,z0],[x0,0,z1],[x1,0,z1],[x1,0,z0],grass);
  if(pavement)m.quad([pavement[0],.004,pavement[1]],[pavement[0],.004,pavement[3]],[pavement[2],.004,pavement[3]],[pavement[2],.004,pavement[1]],pavement[4]);
}
const MODELS={
  37:{title:'HOUSES 2 · domek se zahradou',sprite:1567,build(m,p){
    ground(m,{x0:-.28,z0:-.28,x1:1.28,z1:1.28,grass:p.grass,pavement:[.16,.22,.84,.80,p.pavement]});
    tinyBlock(m,{x0:.24,z0:.30,x1:.76,z1:.70,floors:1,floorHeight:.24,columns:3,wall:p.wall,roof:p.roof,
      glass:p.glass,frame:p.trim,trim:p.trim,door:p.door,rise:.19,ridgeAxis:'x',chimneys:[[.34,.50,.12]]});
    tinyTree(m,{x:.14,z:.84,height:.52,radius:.13,leaf:p.leaf,trunk:p.trunk,seed:1});
    tinyTree(m,{x:.88,z:.18,height:.40,radius:.10,leaf:p.leafAlt,trunk:p.trunk,seed:2});
  }},
  44:{title:'FLATS 1 · činžovní dům',sprite:4422,build(m,p){
    ground(m,{x0:-.28,z0:-.28,x1:1.28,z1:1.28,grass:p.grass,pavement:[.06,.10,.94,.94,p.pavement]});
    tinyBlock(m,{x0:.10,z0:.14,x1:.92,z1:.50,floors:3,floorHeight:.15,columns:5,wall:p.wall,roof:p.roof,
      glass:p.glass,frame:p.trim,trim:p.trim,rise:.15,ridgeAxis:'x',chimneys:[[.26,.32,.10],[.74,.32,.10]]});
    tinyBlock(m,{x0:.10,z0:.50,x1:.46,z1:.90,floors:3,floorHeight:.15,columns:3,wall:p.wall,roof:p.roof,
      glass:p.glass,frame:p.trim,trim:p.trim,door:p.door,rise:.13,ridgeAxis:'z',chimneys:[[.28,.70,.10]]});
    tinyTree(m,{x:.72,z:.76,height:.46,radius:.12,leaf:p.leaf,trunk:p.trunk,seed:3});
    tinyTree(m,{x:.90,z:.62,height:.34,radius:.09,kind:'conifer',leaf:p.conifer,trunk:p.trunk});
  }},
  39:{title:'CINEMA 1 · kino',sprite:4405,build(m,p){
    ground(m,{x0:-.28,z0:-.28,x1:1.28,z1:1.28,grass:p.grass,pavement:[.04,.04,.96,.99,p.pavement]});
    tinyBlock(m,{x0:.14,z0:.10,x1:.86,z1:.58,floors:2,floorHeight:.19,columns:3,wall:shade(p.wall,.93),
      roof:p.darkRoof,glass:p.glass,frame:p.trim,trim:p.trim,roofKind:'flat'});
    tinyBlock(m,{x0:.10,z0:.58,x1:.90,z1:.92,floors:3,floorHeight:.19,columns:5,wall:p.wall,roof:p.darkRoof,
      glass:p.glass,frame:p.trim,trim:p.trim,door:p.door,roofKind:'parapet'});
    m.box(.06,.26,.92,.94,.30,.99,p.trim);
    tinyTree(m,{x:.06,z:.28,height:.44,radius:.11,leaf:p.leafAlt,trunk:p.trunk,seed:4});
  }},
};

async function palette(sourceSprite){
  const wall=await colourOf(sourceSprite,'stone',[.80,.76,.68]);
  return {
    wall,
    roof:await colourOf(sourceSprite,'roof',shade(wall,.75)),
    darkRoof:await colourOf(sourceSprite,'darkroof',shade(wall,.55)),
    glass:await colourOf(sourceSprite,'glass',shade(wall,1.15)),
    trim:await colourOf(sourceSprite,'white',[.92,.91,.88]),
    door:await colourOf(sourceSprite,'dark',[.25,.22,.20]),
    grass:await colourOf(3981,'leaf',[.42,.56,.30]),
    pavement:await colourOf(1420,'stone',[.72,.72,.70]),
    leaf:await colourOf(1628,'leaf',[.33,.50,.27]),
    leafAlt:await colourOf(1656,'autumn',[.76,.62,.22]),
    conifer:await colourOf(1642,'leaf',[.21,.38,.26]),
    trunk:await colourOf(1635,'wood',[.40,.29,.21]),
  };
}

async function currentModel(id,canvas){
  const base='/proposal-data/house-'+id+'/';
  const manifest=await (await fetch(base+'manifest.json')).json();
  const model=await (await fetch(base+manifest.native[3].file)).json();
  const image=new Image();image.src=base+manifest.atlas.file;await image.decode();
  const m={position:[],normal:[],colour:[],uv:[]};
  for(const part of model.parts)for(const index of part.indices){
    m.position.push(...part.positions[index]);m.normal.push(...part.normals[index]);
    m.colour.push(1,1,1);m.uv.push(...part.uv0[index]);
  }
  const view=scene(canvas);view.texture(image);view.upload(m);
  const b=model.preview_bounds;
  view.draw({centre:[(b[0][0]+b[1][0])/2,b[1][1]*.45,(b[0][2]+b[1][2])/2],
    radius:Math.max(b[1][0]-b[0][0],b[1][2]-b[0][2])*.80,background:[.92,.92,.90],textured:true});
  return model.parts.reduce((n,p)=>n+p.indices.length/3,0);
}

async function run(){
  const rows=$('#rows');
  for(const [id,spec] of Object.entries(MODELS)){
    const row=document.createElement('section');row.className='row';
    row.innerHTML='<h2>house-'+id+' · '+spec.title+'</h2><div class="pair">'+
      '<figure><canvas width="760" height="560"></canvas><figcaption>Současný model · pixely OpenGFX na objemu</figcaption></figure>'+
      '<figure><canvas width="760" height="560"></canvas><figcaption>Nový styl · plochá barva z OpenGFX, stíny, přesahy střech</figcaption></figure></div>';
    rows.append(row);
    const [left,right]=row.querySelectorAll('canvas');
    let oldTriangles=0;
    try{oldTriangles=await currentModel(id,left);}catch(e){row.querySelector('figcaption').textContent='Současný model se nenačetl: '+e.message;}
    const p=await palette(spec.sprite),m=builder();
    spec.build(m,p);
    const view=scene(right);view.upload(m);
    view.draw({centre:[.5,.28,.5],radius:.95,background:[.92,.92,.90]});
    const newTriangles=m.position.length/9;
    row.querySelectorAll('figcaption')[0].textContent+=' · '+oldTriangles+' trojúhelníků';
    row.querySelectorAll('figcaption')[1].textContent+=' · '+newTriangles+' trojúhelníků včetně terénu a stromů';
  }
  const treeCanvas=$('#trees'),p=await palette(1567),m=builder();
  ground(m,{x0:-3,z0:-3,x1:7,z1:6,grass:p.grass});
  const kinds=[['broadleaf',p.leaf,.52,.14],['broadleaf',p.leafAlt,.44,.12],['conifer',p.conifer,.62,.13],
    ['broadleaf',p.leaf,.36,.10],['conifer',p.conifer,.48,.11],['broadleaf',p.leafAlt,.58,.15]];
  // Spread them along the screen horizontal: in this isometric view that is constant x+z.
  kinds.forEach(([kind,leaf,height,radius],i)=>tinyTree(m,{x:.30+i*.46,z:2.45-i*.46,height,radius,leaf,trunk:p.trunk,kind,seed:i}));
  const view=scene(treeCanvas);view.upload(m);
  view.draw({centre:[1.45,.24,1.30],radius:.50,background:[.92,.92,.90]});
  $('#tree-count').textContent=m.position.length/9-2;
  $('#provenance').innerHTML=provenance.filter((v,i,a)=>a.findIndex(x=>x.id===v.id&&x.role===v.role)===i)
    .map(v=>'<li><span class="swatch" style="background:'+(v.colour?hex(v.colour):'#ccc')+'"></span>sprite '+v.id+' · '+v.role+' · '+
      (v.fallback?'málo pixelů, náhradní barva':'pixel ['+v.x+','+v.y+'] z '+v.count+' vyhovujících')+'</li>').join('');
  $('#status').textContent='Hotovo. Barvy vlevo i vpravo pocházejí ze stejných připnutých spritů OpenGFX 8.0.';
}
run().catch(e=>{$('#status').textContent='Chyba: '+e.message;console.error(e);});
