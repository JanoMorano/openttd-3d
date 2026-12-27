// GPL-2.0-only. The tropical lumber mill's stages and four native tiles.
const layout=[[0,0,125],[16,0,126],[0,16,127],[16,16,128]];
const first=[2353,2357,2361],labels=['Základy a sloupky','Otevřená hala','Hotová pila'];
const paint={
  125:[{fence:[53,11]},{fence:[55,7]},{fence:[29,37],grass:[17,1],crown:[22,0],trunk:[21,21],log:[57,18],cut:[62,26]}],
  126:[{wall:[28,27],floor:[42,3]},{wall:[10,22],floor:[32,12],window:[32,2]},
    {wall:[45,21],floor:[32,20],window:[50,40],roof:[32,15]}],
  127:[{fence:[18,15]},{fence:[51,15]},{fence:[17,32],grass:[49,1],log:[33,32],cut:[29,31]}],
  128:[{fence:[42,7]},{fence:[42,7]},{fence:[42,7],grass:[22,19]}],
};

function millParts(tiles,stage){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
    const grass=()=>box('grass',.3,0,.3,15.7,.045,15.7);
    const logs=(u,v,length)=>{
      for(const [dx,y] of [[-.95,.8],[.97,.8],[0,2.1]]){
        const rings=Array.from({length:6},(_,i)=>{
          const a=i*Math.PI/3;
          return [u+dx+.68*Math.cos(a),y+.68*Math.sin(a)];
        });
        for(const [name,from,to] of [['log',v,v+length],['cut',v-.035,v],['cut',v+length,v+length+.035]])
          parts.push({kind:'loft',name:`${id}-${name}`,rings:[from,to].map(w=>rings.map(([a,b])=>[x+a,b,z+w]))});
      }
    };
    if(id===125){
      box('fence',13.5,0,.95,14.18,stage===0?1.35:2.35,15.4);
      if(stage===2){
        grass();
        box('trunk',4.7,0,5.55,5.36,8.65,6.21);
        parts.push({kind:'frustum',name:'125-crown',x0:x+2.55,x1:x+7.61,z0:z+3.44,z1:z+8.54,
          y0:6.25,X0:x+3.38,X1:x+6.78,Z0:z+4.41,Z1:z+7.59,y1:16.5,bottom:true});
        logs(11.25,4.35,9.85);
      }
    }else if(id===126){
      const top=[1.55,9.7,10.6][stage];
      box('floor',1.22,0,1.35,14.81,.32,14.74);
      for(const u of [1.22,14.13])box('wall',u,.32,1.35,u+.68,top,14.74);
      for(const v of [1.35,14.08]){
        if(stage===0){box('wall',1.9,.32,v,14.13,top,v+.66);continue;}
        for(const [left,right] of [[1.9,5.17],[9.73,14.13]])box('wall',left,.32,v,right,top,v+.66);
        box('wall',5.17,7.44,v,9.73,top,v+.66);
        box('window',5.29,.34,v+.07,9.61,7.49,v+.14);
      }
      if(stage===2){
        parts.push({kind:'gable',name:'126-roof',axis:'z',m:x+7.9,x0:x+.96,x1:x+15.03,
          z0:z+1.09,z1:z+14.97,eaves:10.6,ridge:20.9,bottom:true});
        for(const u of [1.19,14.84])for(const v of [3.7,7.52,11.38])
          box('window',u-.047,3.8,v,u+.047,5.47,v+1.43);
      }
    }else if(id===127){
      for(const [u,v] of [[1.4,2.75],[1.4,8.9],[1.4,14.34],[12.65,14.34]])
        box('fence',u-.22,0,v-.22,u+.22,stage===0?2.45:4.15,v+.22);
      if(stage===2){
        grass();logs(9.7,2.12,10.86);
        box('fence',1.23,0,2.75,1.57,1.25,14.36);
        box('fence',1.4,0,14.12,12.65,1.25,14.52);
      }
    }else{
      box('fence',14.25,0,1.1,14.82,1.28,14.55);
      if(stage===2){
        grass();box('fence',1.36,0,14,14.82,1.55,14.55);
        for(const u of [1.46,7.95,14.38])box('fence',u-.19,0,14.0,u+.19,2.57,14.55);
      }
    }
  }
  return parts;
}

function frame(tiles,stage){
  return {label:labels[stage],sources:[2022,...tiles.map(([,,id])=>first[stage]+id-125)],
    materialGround:tiles.map(([x,z])=>[x,z,2022]),parts:()=>millParts(tiles,stage),
    material:name=>{
      const [id,part]=name.split('-');
      return {sprite:first[stage]+Number(id)-125,rect:[...paint[id][stage][part],2,2]};
    }};
}

const stages=[2,0,1];
const description='Tropická pila má nativní půdorys 2 × 2 a tři stavy ze spritů 2353–2364. Základy mají nízké zdi, rozestavěná hala má vjezd a hotová hala dostává červenou sedlovou střechu. Klády mají válcový objem s odlišeným řezem. Strom má jednoduchou prostorovou korunu.';
export const LUMBER_MILL_TRACES={
  'industry-25':{category:1,name:'Tropická pila',description,fixedPreview:true,frames:stages.map(stage=>frame(layout,stage))},
};
for(let id=125;id<=128;id++){
  LUMBER_MILL_TRACES[`industry-tile-${id}`]={category:1,name:`Tropická pila · díl ${id}`,description,
    fixedPreview:true,frames:stages.map(stage=>frame([[0,0,id]],stage))};
}
