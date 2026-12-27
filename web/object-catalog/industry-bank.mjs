// GPL-2.0-only. The temperate bank spans two native tiles along catalog Z.
const ink=(sprite,...rect)=>({sprite,rect});

function bankRegion(lower,upper){
  const parts=[];
  function box(name,x0,y0,z0,x1,y1,z1){
    z0=Math.max(z0,lower);z1=Math.min(z1,upper);
    if(z1>z0)parts.push({kind:'box',name,x0,y0,z0:z0-lower,x1,y1,z1:z1-lower,bottom:true});
  }
  return {parts,box};
}

function bankParts(lower,upper){
  const {parts,box}=bankRegion(lower,upper);
  function roof(z0,z1,eaves){
    const start=Math.max(z0,lower),end=Math.min(z1,upper);
    if(end<=start)return;
    parts.push({kind:'gable',name:'glazed-roof',axis:'z',m:7.8,x0:1.75,x1:13.05,
      z0:start-lower,z1:end-lower,eaves,ridge:eaves+3.1,bottom:true});
    box('parapet',1.25,eaves-.8,z0,1.77,eaves+.95,z1);
    box('parapet',13.05,eaves-.8,z0,13.58,eaves+.95,z1);
    for(const z of [z0,z1])box('parapet',1.32,eaves-.8,z-.22,13.5,eaves+.95,z+.22);
    for(let z=z0+1.25;z<z1-.35;z+=1.38){
      if(z<start||z>=end)continue;
      for(const x of [1.75,13.05])parts.push({kind:'brace',name:'roof-rib',
        from:[x,eaves+.12,z-lower],to:[7.8,eaves+3.22,z-lower],width:.075});
    }
  }
  function longWindows(z0,z1,count){
    const width=(z1-z0)/count;
    for(let i=0;i<count;i++){
      const z=z0+i*width;
      for(const [x,side] of [[1,-1],[13.2,1]]){
        const face=x+side*.12;
        box('window',Math.min(x,face),2.95,z+.53,Math.max(x,face),15.45,z+width-.46);
        box('pilaster',x-.28,1.05,z+.13,x+.32,18.05,z+.47);
      }
    }
  }
  for(const [z0,z1] of [[.85,12.25],[19.85,31.05]]){
    box('wall',1,1.05,z0,13.2,18.55,z1);
    roof(z0+.22,z1-.22,18.95);
    longWindows(z0,z1,4);
  }
  box('wall',1,1.05,12.15,13,22.3,19.95);
  box('plinth',.85,0,.8,13.35,1.05,31.15);
  roof(12.36,19.78,22.7);
  box('entrance',13,1.05,13.26,13.22,19.7,18.74);
  box('canopy',12.7,19.68,12.2,14.55,22.82,19.8);
  for(const z of [12.4,13.15,18.45,19.17])box('pilaster',13.18,1.05,z,14.18,20.1,z+.32);
  for(const [z,direction] of [[.86,-1],[31.04,1]])for(const x of [2.4,5.25,8.1,10.95]){
    const a=z+direction*.17,b=z-direction*.03;
    box('window',x,2.95,Math.min(a,b),x+1.45,15.45,Math.max(a,b));
    box('pilaster',x-.44,1.05,z-.21,x-.14,18.05,z+.21);
  }
  return parts;
}

function bankPaint(name,[x,y,z]){
  if(name==='glazed-roof')return y>.2?ink(2181,20,10,7,5):ink(2180,41,5,4,3);
  if(name==='roof-rib')return ink(2181,24,12,2,2);
  if(name==='entrance')return ink(2181,54,15,2,5);
  if(name==='window')return x>0||z>0?ink(2180,53,18,2,3):ink(2181,6,25,2,4);
  if(name==='canopy')return ink(2181,40,15,3,2);
  if(name==='pilaster'||name==='parapet')return ink(2180,54,12,2,2);
  if(name==='plinth')return ink(2180,30,31,2,3);
  return ink(2181,35,27,1,4);
}

function alternateBankParts(lower,upper){
  const {parts,box}=bankRegion(lower,upper);
  box('brick',1,0,1.35,12.15,32.6,30.6);
  box('roof-deck',1.18,32.58,1.55,12.36,33.18,30.38);
  box('coping',.85,33.1,1.22,1.65,35.28,30.7);
  box('coping',11.92,33.1,1.22,12.74,35.28,30.7);
  for(const z of [1.24,29.97])box('coping',1.65,33.1,z,11.92,35.28,z+.73);
  box('portal',11.87,1.9,6.12,12.58,33.03,25.9);
  box('glass',12.52,3.8,9.98,12.65,30.5,22.0);
  for(const z of [6.25,8.48,22.57,24.78]){
    box('stone-column',12.69,2.4,z,13.43,31.98,z+.68);
  }
  box('coping',12.2,31.88,6.02,13.74,34.38,26.0);
  box('steps',12.34,0,6.02,15.02,1.09,26.0);
  box('steps',12.34,1.09,6.02,14.48,2.02,26.0);
  box('steps',12.34,2.02,6.02,13.93,2.9,26.0);
  for(const [low,high] of [[1.38,6.15],[25.88,30.58]])box('coping',11.9,15.8,low,12.74,17.13,high);
  for(const y of [5.1,20.0]){
    for(const z of [2.28,4.59,26.54,28.76])box('side-window',12.14,y,z,12.24,y+9.48,z+.95);
    for(const z of [3.65,7.44,11.23,15.02,18.81,22.60,26.39])box('side-window',.936,y,z,1.005,y+9.48,z+1.23);
    for(const z of [1.18,30.62])for(const x of [2.25,4.65,7.05,9.45])
      box('side-window',x,y,z,x+1.14,y+9.48,z+.18);
  }
  box('coping',.84,15.8,1.24,1.09,17.13,30.7);
  for(const z of [1.2,30.57])box('coping',1.0,15.8,z,12.16,17.13,z+.17);
  return parts;
}

function alternatePaint(name,[x]){
  if(name==='roof-deck')return ink(2187,39,5,3,2);
  if(name==='glass')return ink(2187,41,36,3,2);
  if(name==='side-window')return ink(2187,3,29,2,3);
  if(name==='brick')return x>0?ink(2186,4,13,3,2):ink(2187,8,47,3,2);
  if(name==='portal'||name==='stone-column')return ink(2187,48,34,3,2);
  return ink(2186,5,20,3,2);
}

const temperate={parts:bankParts,paint:bankPaint,source:[2180,2181]};
const alternate={parts:alternateBankParts,paint:alternatePaint,source:[2186,2187]};
function frame(tiles,lower,upper,finished,style=temperate){
  const materialGround=tiles.map((id,i)=>[0,i*16,finished?id:2022]);
  return {label:finished?'Hotovo · nativní chodník a zeleň':'Stavba · holý podklad',
    materialGround,sources:[...new Set([...materialGround.map(([,,id])=>id),...style.source])],
    parts:()=>style.parts(lower,upper),material:style.paint};
}

const description='Banka v mírném podnebí má dvě nízká křídla, vyvýšený vstup a tři zelené světlíky. Obě nativní dlaždice sdílejí jednu budovu. Stavební stav používá stejnou budovu na holé zemi. Zadní fasáda přebírá vzorky oken ze zdrojových snímků.';
const alternateDescription='Banka pro arktické i tropické podnebí spojuje dvě dlaždice. Před zapuštěným tmavým zasklením stojí čtyři sloupy a kamenné schodiště. Po dokončení se zobrazí původní chodník se záhony. Zadní fasáda přebírá materiál oken z viditelného zdiva.';
export const BANK_TRACES={
  'industry-12':{category:1,name:'Banka · mírné podnebí',description,
    frames:[true,false].map(done=>frame([2182,2183],0,32,done))},
  ...Object.fromEntries([58,59].map((id,i)=>[`industry-tile-${id}`,{
    category:1,name:`Banka · díl ${id}`,description,extraSprites:[i?2180:2181],
    frames:[true,false].map(done=>frame([2182+i],i*16,(i+1)*16,done)),
  }])),
  'industry-16':{category:1,name:'Banka · arktické a tropické podnebí',description:alternateDescription,
    frames:[true,false].map(done=>frame([2184,2185],0,32,done,alternate))},
  ...Object.fromEntries([89,90].map((id,i)=>[`industry-tile-${id}`,{
    category:1,name:`Arktická a tropická banka · díl ${id}`,description:alternateDescription,
    extraSprites:[i?2186:2187],frames:[true,false].map(done=>frame([2184+i],i*16,(i+1)*16,done,alternate)),
  }])),
};
