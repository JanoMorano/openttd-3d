// GPL-2.0-only. Toyland candyfloss and its post-harvest native tile.
const layouts=[
  [...Array.from({length:16},(_,i)=>[i%4,Math.floor(i/4)]),[4,1],[4,2]],
  [...Array.from({length:20},(_,i)=>[Math.floor(i/5),i%5]),[4,1],[4,2],[4,3]],
].map(tiles=>tiles.map(([x,z])=>[16*x,16*z]));
const sizes=[[2.15,4.7],[3.3,8.35],[3.55,11.3],[4.13,13.2]];
const stems=[[3.06,10.96,16.3],[11.68,13.24,17.4],[4.59,1.56,16.8],[13.46,5.51,16.8]];
const stalkPixels=[[27,14],[32,23],[11,35],[13,39],[22,0]];
const flossPixels=[[[26,1],[30,0]],[[31,0],[32,0]],[[28,1],[36,2]],[[37,0],[38,2]]];
const labels=['Malá vata','První růst','Dorůstání','Zralá vata','Po sklizni'];

function frame(tiles,stage,prefix=''){
  const sprite=2072+stage,parts=[];
  for(const [x,z] of tiles)for(const [u,v,h] of stems){
    const cx=x+u,cz=z+v;
    parts.push({kind:'box',name:'stem',x0:cx-.34,y0:0,z0:cz-.34,
      x1:cx+.34,y1:h,z1:cz+.34});
    if(stage===4)continue;
    const [radius,height]=sizes[stage];
    const profile=[[-.36,.19],[-.26,.68],[-.06,.99],[.15,1],[.32,.68],[.46,.21]];
    const rings=profile.map(([offset,r])=>Array.from({length:10},(_,i)=>{
      const a=i/10*2*Math.PI;
      return [cx+radius*r*Math.cos(a)+.98*offset,h+(offset+.4)*height*2,cz+radius*r*Math.sin(a)*.94];
    }));
    parts.push({kind:'loft',name:'floss',rings});
  }
  return {label:prefix+labels[stage],sources:[2077,sprite],materialGround:tiles.map(([x,z])=>[x,z,2077]),
    parts:()=>parts,material:(name,[,up])=>{
      const point=name==='stem'?stalkPixels[stage]:flossPixels[stage][up>.12?1:0];
      return {sprite,rect:[...point,2,2]};
    }};
}

const stages=[3,0,1,2],description='Čtyři stavy cukrové vaty podle spritů 2072–2075. Čtyři modré stonky zůstávají na pozicích odečtených z předlohy. Růžové trsy rostou na stejných stoncích, po sklizni zůstává stav 2076. Obě nativní sestavy používají šedý podklad 2077.';
export const CANDYFLOSS_TRACES={
  'industry-26':{category:1,name:'Les cukrové vaty',description,sourceClimate:3,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
  'industry-tile-129':{category:1,name:'Cukrová vata · díl 129',description,sourceClimate:3,fixedPreview:true,
    frames:stages.map(stage=>frame([[0,0]],stage))},
  'industry-tile-130':{category:1,name:'Cukrová vata po sklizni · díl 130',description,sourceClimate:3,
    frames:[frame([[0,0]],4)]},
};
