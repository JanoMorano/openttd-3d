// GPL-2.0-only. Native tropical water supply and water tower.
const wellLayout=[[0,0,118],[16,0,119],[0,16,118],[16,16,119]];
const stages=[2,0,1];
const labels=['První konstrukce','Rozestavěno','Hotovo'];
const source={118:[2347,2348,2349],119:[2350,2351,2352],120:[2344,2345,2346]};

function waterParts(tiles,stage){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
    const tube=(name,from,to,width)=>{
      const shift=([a,b,c])=>[x+a,b,z+c];
      parts.push({kind:'brace',name:`${id}-${name}`,from:shift(from),to:shift(to),width});
    };
    const drum=(name,cx,cz,profile,count)=>parts.push({kind:'loft',name:`${id}-${name}`,
      rings:profile.map(([y,r])=>Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return [x+cx+r*Math.cos(a),y,z+cz+r*Math.sin(a)];
      }))});

    if(id===118){
      for(const depth of [4,8,12]){
        box('leg',6.9,0,depth-.22,7.37,30,depth+.22);
        drum('blue',7.23,depth,[[29.9,1.58],[33.6,1.58],[34,1.12]],8);
        if(stage>0){
          drum('blue',7.23,depth,[[0,1.37],[.55,1.78],[10.35,1.78],[11,1.47]],10);
          tube('leg',[7.23,11,depth],[7.23,30,depth],.26);
        }
      }
      if(stage===2)for(const depth of [3.1,8.0,12.9]){
        tube('headframe',[5.0,0,depth],[5.0,41,depth],.31);
        tube('headframe',[5.0,40.5,depth],[7.23,40.5,depth],.34);
        tube('headframe',[7.23,40.5,depth],[7.23,33.72,depth],.34);
      }
    }else if(id===119){
      for(const depth of [5,10.8]){
        drum('filter',4.0,depth,[[0,1.65],[.28,1.85],[8.65,1.85],[9.2,1.5]],10);
        tube('leg',[4,8.5,depth],[4,20.5,depth],.27);
        tube('leg',[4,20.5,depth],[8.4,20.5,depth],.27);
        tube('leg',[8.4,20.5,depth],[8.4,6,depth],.27);
      }
      for(const depth of [5.0,6.6,8.2,9.8,11.4])
        tube('grate',[7.5,4.6,depth],[15.4,4.6,depth],.23);
      for(const length of [8.2,11.9,15.2]){
        tube('leg',[length,0,5],[length,4.6,5],.18);
        tube('leg',[length,0,11.4],[length,4.6,11.4],.18);
      }
      if(stage>0){
        drum('blue',9.4,8.4,[[5.65,1.85],[6.05,2.1],[12.15,2.1],[12.6,1.83]],10);
        for(let y=8.5;y<21;y+=2)tube('grate',[12,y,5.1],[12,y,11.3],.29);
      }
      if(stage===2){
        for(const depth of [3.9,12.0])for(const length of [6.8,12.7])
          tube('headframe',[length,0,depth],[length,28,depth],.34);
        for(const depth of [3.9,12.0])
          tube('headframe',[6.8,28,depth],[12.7,28,depth],.34);
        for(const length of [6.8,12.7])
          tube('headframe',[length,28,3.9],[length,28,12],.34);
      }
    }else{
      for(const i of [0,1,2]){
        const a=Math.PI/2+i*Math.PI*2/3,cx=8+4.83*Math.cos(a),cz=8+4.83*Math.sin(a);
        box('leg',cx-.255,0,cz-.255,cx+.255,30.4,cz+.255);
      }
      drum('blue',8,8,[[28.5,4.7],[29.5,5.37],[33.8,5.37]],16);
      if(stage>0)for(const y of [33.8,44.6]){
        drum('band',8,8,[[y,5.4],[y+5.25,5.4]],16);
        drum('blue',8,8,[[y+5.25,5.46],[y+10.8,5.46]],16);
      }
      const top=stage===0?34:55.4;
      drum('lip',8,8,[[top,5.4],[top+1.68,5.52],[top+1.68,4.97],[top-4.1,4.97]],16);
      if(stage===2)drum('water',8,8,[[top-1.6,4.95],[top-1.48,4.95]],16);
    }
  }
  return parts;
}

const samples={
  118:[{leg:[21,18]}, {leg:[23,9]}, {leg:[7,19],headframe:[22,1]}],
  119:[{leg:[19,1],grate:[20,7],filter:[4,19]}, {leg:[21,3],grate:[20,7],filter:[5,21]},
    {leg:[4,13],grate:[24,15],filter:[5,31],headframe:[25,1]}],
  120:[{leg:[34,3],lip:[27,1]}, {leg:[34,3],lip:[27,1],band:[33,18]},
    {leg:[39,34],lip:[14,0],band:[33,18],water:[20,2]}],
};
const blue={118:[[25,3],[25,3],[25,14]],119:[null,[21,8],[21,18]],120:[[38,20],[38,20],[38,20]]};
function frame(tiles,stage){
  return {label:labels[stage],sources:[4550,...new Set(tiles.map(([,,id])=>source[id][stage]))],
    materialGround:tiles.map(([x,z])=>[x,z,4550]),parts:()=>waterParts(tiles,stage),
    material:name=>{
      const [id,part]=name.split('-');
      const [x,y]=part==='blue'?blue[id][stage]:samples[id][stage][part];
      return {sprite:source[id][stage],rect:[x,y,2,2]};
    }};
}

const well='Nativní půdorys 2 × 2 spojuje dvojice vrtů a úpraven vody. Podklad 4550 a sprity 2347–2352 dodávají materiály tří stavebních stavů. Čerpadla, nádrže, potrubí, rošty a nosné rámy jsou samostatné objemy.';
const tank='Vodárenská věž má tři nohy, otevřený zásobník a tři nativní stavy podle spritů 2344–2346. Modrá hladina leží pod horním okrajem a je viditelná až po dokončení.';
export const WATER_TRACES={
  'industry-21':{category:1,name:'Zdroj vody',description:well,fixedPreview:true,frames:stages.map(stage=>frame(wellLayout,stage))},
  'industry-22':{category:1,name:'Vodárenská věž',description:tank,fixedPreview:true,frames:stages.map(stage=>frame([[0,0,120]],stage))},
};
for(const id of [118,119,120]){
  WATER_TRACES[`industry-tile-${id}`]={category:1,name:`${{118:'Čerpadla',119:'Úpravna vody',120:'Vodárenská věž'}[id]} · díl ${id}`,
    description:id===120?tank:well,fixedPreview:true,frames:stages.map(stage=>frame([[0,0,id]],stage))};
}
