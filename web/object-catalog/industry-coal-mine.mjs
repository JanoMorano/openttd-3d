// GPL-2.0-only. Classic coal mine's four native layouts and seven native tiles.
const layouts=[
  [[1,1,0],[2,1,2],[0,0,5],[0,1,6],[0,2,3],[2,2,3]],
  [[1,1,0],[2,1,2],[0,2,0],[1,2,2],[0,1,3],[0,0,3],[1,0,4],[2,0,4],[2,2,4]],
  [[0,0,0],[1,0,2],[2,0,5],[0,1,3],[1,1,3],[2,1,6]],
  [[1,0,0],[2,0,2],[3,0,4],[0,1,5],[1,1,0],[2,1,2],[3,1,3],[0,2,6],[1,2,4],[2,2,3]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const labels=['Základy','Otevřená stavba','Dopravník','Hotovo'];
const native={
  0:[[3924,2011],[3924,2012],[3924,2013],[2022,2013]],
  1:[[2022,2013],[2022,2014],[2022,2015]],
  2:[[3924,2016],[3924,2017],[3924,2018],[2022,2018]],
  3:[[3924,2019],[3924,2020],[3924,2021],[2022,2021]],
  4:[[3924,0],[3924,0],[2022,0],[2025,0]],
  5:[[3924,0],[3924,0],[2022,0],[2023,0]],
  6:[[3924,0],[3924,0],[2022,0],[2024,0]],
};
const walls={0:[[16,5],[33,23],[33,30]],1:[[33,30],[33,30],[33,30]],
  2:[[23,0],[29,3],[45,18]],3:[[16,5],[9,11],[29,11]]};
const roofs={0:[12,10],1:[9,10],2:[12,12],3:[6,4]};
const windows={0:[23,23],1:[23,23],2:[43,16],3:[1,16]};
const frameSteel={0:[[14,3],[17,1],[20,0]],1:[[20,0],[20,0],[20,0]],
  3:[[14,3],[11,2],[10,0]]};
const frameCoords=[[6.8,4.1],[12.2,4.1],[6.8,10.6],[12.2,10.6]];

function frame(tiles,stage,prefix='',turn=0){
  const parts=[],materials=new Map(),sources=new Set();
  const materialGround=[];
  for(const [x,z,id] of tiles){
    const [ground,drawing]=native[id][id===1?turn:stage],s=Math.min(stage,2);
    sources.add(ground);
    if(drawing)sources.add(drawing);
    if(id>=4&&stage===3)sources.add(2022);
    materialGround.push([x,z,id>=4&&stage===3?2022:ground]);
    const add=(part,sprite,point,size=[3,2])=>{
      const {name}=part;
      materials.set(name,{sprite,rect:[...point,...size]});
      parts.push(part);
    };
    const box=(role,x0,y0,z0,x1,y1,z1,point,sprite=drawing)=>add({kind:'box',name:`${id}-${role}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true},sprite,point);
    const bar=(role,[u,y,v],[a,b,c],width,point,sprite=drawing)=>add({kind:'brace',
      name:role==='belt'?role:`${id}-${role}`,from:[x+u,y,z+v],to:[x+a,b,z+c],width},sprite,point);
    if(id>=4){
      if(stage!==3)continue;
      const cx={4:7.7,5:7.3,6:8.55}[id],cz={4:8,5:9.1,6:8.6}[id];
      const profile=[[0,6.1],[1.28,5.25],[3.77,3.83],[6,1.81],[6.62,.49]];
      const rings=profile.map(([y,r],j)=>Array.from({length:10},(_,i)=>{
        const a=i/10*2*Math.PI,shape=1+.14*Math.sin(a*3+id+j*.3);
        return [x+cx+r*shape*Math.cos(a),y,z+cz+r*.9*shape*Math.sin(a)];
      }));
      add({kind:'loft',name:`pile-${id}`,rings},ground,{4:[33,15],5:[23,18],6:[30,7]}[id],[7,4]);
      continue;
    }

    const mineHead=id<2,elevated=id!==2;
    const single=tiles.length===1&&id>0;
    const [x0,z0,x1,z1]=single?{1:[4.5,4,13.35,12.5],2:[3.5,.4,12.25,15.45],3:[4,3.75,13.1,12.75]}[id]:
      mineHead?[4.78,2.7,13.7,12.76]:id===2?[.85,2.4,15.31,13.78]:[2.62,3.1,12.43,12.74];
    const y0=elevated?7.2:0,eaves=single?[0,15.8,14.4,21.6][id]:mineHead?17.95:19.1;
    const ridge=single?[0,20,20.3,29.3][id]:mineHead?23.2:26.15;
    const rows=id===2?(single?[2,8.5]:[4.42,12.2]):[y0+3.62];
    if(elevated){
      const steel=frameSteel[id][s];
      if(single)for(const [edge,along] of [[x0,true],[x1,true],[z0,false],[z1,false]]){
        const at=(i,h)=>along?[edge,h,z0+(z1-z0)*i/4]:[x0+(x1-x0)*i/4,h,edge];
        for(let i=0;i<4;i++){
          bar('steel',at(i,0),at(i,y0),.48,steel);
          bar('steel',at(i,0),at(i+1,y0),.45,steel);
        }
      }
      for(const u of [x0+.2,x1-.2])for(const v of [z0+.2,z1-.2])
        box('steel',u-.15,0,v-.15,u+.15,y0,v+.15,steel);
      for(const u of [x0+.18,x1-.18]){
        bar('steel',[u,.24,z0+.35],[u,y0,z1-.35],.2,steel);
        bar('steel',[u,.24,z1-.35],[u,y0,z0+.35],.2,steel);
      }
    }
    const wall=walls[id][s];
    if(stage===0||stage===1&&!mineHead){
      const top=stage===0?y0+1.55:eaves;
      for(const u of [x0,x1-.53])box('wall',u,y0,z0,u+.53,top,z1,wall);
      for(const v of [z0,z1-.54])box('wall',x0+.53,y0,v,x1-.53,top,v+.54,wall);
    }else{
      box('wall',x0,y0,z0,x1,eaves,z1,wall);
      for(const v of [z0,z1])for(let u=x0+1;u<x1-1.6;u+=2.9)
        if(stage>=2)for(const y of rows)
          box('window',u,y,v-.065,u+1.36,y+2.55,v+.065,windows[id]);
      if(!mineHead)for(const [side,u] of [['x0',x0],['x1',x1]])
        for(let v=z0+1.2;v<z1-2;v+=3)
          for(const y of rows)
            box('window-'+side,u-.065,y,v,u+.065,y+2.55,v+1.36,windows[id]);
    }
    if(stage>=2){
      const lengthwise=single&&id===2,middle=lengthwise?(x0+x1)/2:(z0+z1)/2;
      add({kind:'gable',name:`${id}-roof`,x0:x+x0-.14,x1:x+x1+.14,z0:z+z0-.16,z1:z+z1+.16,
        axis:lengthwise?'z':'x',m:(lengthwise?x:z)+middle,eaves,ridge,bottom:true},drawing,roofs[id],[7,4]);
      if(lengthwise)for(let v=z0+.34;v<=z1;v+=.99){
        for(const u of [x0-.1,x1+.1])bar('roof-rib',[u,eaves+.13,v],[middle,ridge+.13,v],.15,[16,16]);
      }else if(!mineHead)for(let u=x0+.34;u<=x1;u+=.79){
        const rib=id===2?[16,16]:[8,9];
        for(const v of [z0-.1,z1+.1])
          bar('roof-rib',[u,eaves+.13,v],[u,ridge+.13,middle],.15,rib);
      }
    }
    if(mineHead&&stage>0){
      const height=stage===1?35.6:single?38.5:42.4,steel=frameSteel[id][s];
      if(single){
        for(const v of [6.4,10.4]){
          for(const u of [7.6,11.3])bar('tower',[u,16,v],[u,height,v],.73,steel);
          bar('tower',[7.6,19,v],[11.3,height,v],.65,steel);
        }
      }else{
        for(const [u,v] of frameCoords)bar('tower',[u,17.1,v],[u,height,v],.28,steel);
        for(const v of [4.1,10.6]){
          bar('tower',[6.8,height,v],[12.2,height,v],.21,steel);
          bar('tower',[6.8,22.64,v],[12.2,height-.27,v],.17,steel);
        }
      }
      if(stage>=2){
        const hub=single?36.8:40.3;
        for(const v of single?[6.4,10.4]:[6.8,8.4]){
          const point=(angle,radius)=>[9.5+radius*Math.cos(angle),hub+(single?1.6:1.43)*radius*Math.sin(angle),v];
          for(let i=0;i<12;i++)
            bar('wheel-rim',point(i*Math.PI/6,2.38),point((i+1)*Math.PI/6,2.38),single?.58:.36,steel);
          for(let i=0;i<5;i++){
            const angle=2*Math.PI*(i/5+.061*turn);
            bar('wheel-spoke',point(angle,.3),point(angle,2.25),single?.38:.22,[22,7]);
          }
          if(single)bar('belt',[9.5,40.5,v],[26.5,23,v],.39,steel);
          else bar('belt',[9.5,41.25,v],[21.5,23.5,v],.235,steel);
        }
        bar('wheel-axle',[9.5,hub,single?5.9:4.1],[9.5,hub,single?10.9:10.6],single?.85:.42,steel);
      }
    }
  }
  const id=tiles[0][2];
  const drawing=tiles.length===1&&stage>=2&&id>=1&&id<=3?{
    sprite:native[id][id===1?turn:stage][1],left:id===2?-24:-16,top:[0,-25,-13,-17][id],
    centre:()=>[null,[8.925,8.25],[7.875,7.925],[8.55,8.25]][id],
  }:undefined;
  return {label:prefix||labels[stage],sources:[...sources],materialGround,drawing,parts:()=>parts,
    material:name=>materials.get(name)};
}

const stages=[3,0,1,2];
const description='Uhelný důl má čtyři nativní půdorysy. Z ocelových základů vyrostou věž a haly, dvojice pásů se napojí na střechu vedlejšího dílu. Hromady uhlí s materiály 2023–2025 mají vlastní objem. Ocel, zdivo a střechy berou barvy ze spritů 2011–2021. Skryté plochy jsou odvozené z předlohy.';
export const COAL_MINE_TRACES={
  'industry-0':{category:1,name:'Uhelný důl',description,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · ${labels[stage]}`)))},
};
const tileNotes={
  0:'Ze spritů 2011–2013 vznikly čtyři stavební stavy. Kola vznikla postupem z měděného dolu, ale průměr, umístění a náklon pásů sledují siluetu uhelného dolu.',
  1:'Tři provozní snímky 2013–2015 od (−16, −25) používají pevnou konstrukci a pohyblivé paprsky. Podle House‑4 jsou obě kola a pásy prostorové. Při 90° a 270° se pásy překrývají, zadní stěna v 180° vychází z protější. Obrys ocelových výztuh je přibližný.',
  2:'Po základech 2016 a zdivu 2017 určuje 2018 od (−24, −13) podélný hřeben a dvě řady oken. V 90° a 270° se ukazují oba štíty. Protější stěna v 180° používá kresbu viditelné fasády podle House‑7.',
  3:'Po stavebních stavech 2019 a 2020 je hala 2021 od (−16, −17) na samostatných vzpěrách. Oproti dílu 2 má kratší hřeben v příčném směru. V 90° a 270° jsou vidět boční výztuhy, pro 180° jsou okna odvozena podle House‑7.',
};
for(let id=0;id<=6;id++){
  const tile=[[0,0,id]];
  COAL_MINE_TRACES[`industry-tile-${id}`]={category:1,name:`Uhelný důl · díl ${id}`,description:tileNotes[id]??description,
    fixedPreview:true,frames:id===1?[0,1,2].map(turn=>frame(tile,3,`Kolo · snímek ${turn+1}`,turn)):
      stages.map(stage=>frame(tile,stage))};
}
