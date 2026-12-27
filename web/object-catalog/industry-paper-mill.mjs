// GPL-2.0-only. Paper Mill layout and draw states from the native tables.
const layout=[[0,0,64],[1,0,65],[2,0,66],[3,0,67],[0,1,68],[1,1,69],
  [2,1,67],[3,1,67],[0,2,66],[1,2,71],[2,2,71],[3,2,70]];
const sprites={
  64:[2200,2201,2201,2202],65:[0,0,0,2214],66:[2203,2204,2204,2205],67:[0,0,0,2206],
  68:[0,2207,2208,2208],69:[0,2207,2208,2209],70:[0,2210,2211,2212],71:[0,2210,2211,2213],
};
const states=[3,0,1,2],labels=['Základy','První konstrukce','Rozestavěno','Hotovo'];

function tileParts(tile,stage,x,z){
  const sprite=sprites[tile][stage];
  if(!sprite)return [];
  const parts=[];
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${tile}-${name}`,
    x0:x+x0,y0,z0:z+z0,x1:x+x1,y1,z1:z+z1,bottom:true});
  const roof=(x0,z0,x1,z1,eaves,ridge)=>parts.push({kind:'gable',name:`${tile}-roof`,axis:'z',m:x+(x0+x1)/2,
    x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,eaves,ridge,bottom:true});
  const round=(name,cx,cz,bands,count=10)=>parts.push({kind:'loft',name:`${tile}-${name}`,
    rings:bands.map(([y,r])=>Array.from({length:count},(_,i)=>{
      const a=i/count*2*Math.PI;
      return [x+cx+r*Math.cos(a),y,z+cz+r*Math.sin(a)];
    }))});
  function shell(x0,z0,x1,z1,top){
    box('brick',x0,0,z0,x0+.66,top,z1);
    box('brick',x1-.66,0,z0,x1,top,z1);
    box('brick',x0+.66,0,z0,x1-.66,top,z0+.67);
    box('brick',x0+.66,0,z1-.67,x1-.66,top,z1);
  }
  function windows(xLine,zMin,zMax,levels){
    for(const y of levels)for(let depth=zMin;depth<zMax;depth+=2.32)
      box('window',xLine-.035,y,depth,xLine+.045,y+2.7,depth+1.12);
  }

  if(tile===64){
    if(stage===0)shell(.48,.52,15.46,15.7,2.4);
    else if(stage<3){
      shell(.65,.55,14.95,8.5,23.4);
      shell(.65,8.5,14.95,15.7,8.25);
    }else{
      box('brick',.65,0,.55,14.95,22.95,8.6);
      box('roof',.51,22.95,.42,15.09,24.02,8.74);
      box('brick',.65,0,8.6,14.95,10.6,15.92);
      roof(.45,8.59,15.12,16,10.6,16.3);
      windows(14.95,1.3,7.3,[5.6,15.9]);
      windows(.65,1.3,7.3,[5.6,15.9]);
    }
  }
  if(tile===65){
    const outline=[[.45,0],[15.12,0],[15.12,11.8],[.45,11.8]];
    parts.push({kind:'loft',name:'65-canopy',rings:[-.75,0].map(y=>outline.map(([a,b])=>[x+a,y+10.6-.11*b,z+b]))});
    for(const side of [.53,14.92])for(const depth of [2.4,10.6])box('post',side-.19,0,depth-.2,side+.19,10.1,depth+.2);
  }
  if(tile===66||tile===67){
    if(stage===0){
      shell(1.05,2,7.75,10,3.8);
      shell(7.75,7.2,12.95,13.55,2.7);
    }else if(stage<3){
      shell(1.05,2,7.75,10,23.0);
      shell(7.75,7.2,12.95,13.55,12.7);
    }else{
      box('brick',1.05,0,2,7.75,23,10);
      roof(.95,1.9,7.86,10.1,23,27.8);
      box('brick',7.75,0,7.2,12.95,12.7,13.55);
      roof(7.68,7.1,13.05,13.65,12.7,15.6);
      windows(7.75,2.82,8.75,[8,17]);
      windows(1.05,2.82,8.75,[8,17]);
      windows(12.95,8.75,12.1,[4.7]);
      if(tile===67)round('pipe',5.04,11.32,[[0,1.34],[16.65,1.34],[17.22,1.18]]);
    }
  }
  if(tile===68||tile===69){
    box('paving',0,0,0,16,.07,16);
    for(const [cx,cz,r,high] of [[3.5,4.0,1.68,56.6],[6.06,5.45,1.44,36.8]]){
      const top=stage===1?22.5:high;
      round('stack',cx,cz,[[.07,r+.21],[3.1,r+.13],[top-.7,r],[top,r+.09],[top,r*.70],[top-1.6,r*.67]]);
    }
    if(stage>=2){
      box('brick',.32,.08,.32,15.65,1.7,1.06);
      box('brick',.32,.08,1.06,1.07,1.7,15.65);
      box('brick',1.07,.08,14.93,15.65,1.7,15.65);
    }
    if(tile===69&&stage===3)for(const [a,b] of [[7.65,9.0],[10.45,9.0],[8.95,11.51],[11.68,11.51],[13.07,9.2]])
      round('roll',a,b,[[.08,1.05],[3.45,1.05],[3.65,.91]],8);
  }
  if(tile===70||tile===71){
    box('paving',0,0,0,16,.07,16);
    if(stage===2)shell(1.15,1.05,7.42,5.7,9.4);
    if(stage===3){
      box('brick',1.15,0,1.05,7.42,9.4,5.7);
      roof(1.03,.96,7.55,5.84,9.4,13.15);
      if(tile===71)for(const [y,xs] of [[.98,[5.5,7.25,9,10.75,12.5]],[2.5,[6.37,8.12,9.87,11.62]],[4.02,[7.25,9,10.75]]]){
        for(const cx of xs)parts.push({kind:'loft',name:'71-log',rings:[7.1,14.6].map(depth=>
          Array.from({length:8},(_,i)=>{
            const a=i*Math.PI/4;
            return [x+cx+.87*Math.cos(a),y+.86*Math.sin(a),z+depth];
          }))});
      }
    }
  }
  return parts;
}

const patches={
  2200:{brick:[57,11]},2201:{brick:[30,1]},2202:{brick:[49,8],roof:[12,23],window:[20,41,1,1]},
  2203:{brick:[23,11]},2204:{brick:[9,4]},2205:{brick:[5,15],roof:[13,15],window:[30,33]},
  2206:{brick:[12,18],roof:[23,21],window:[30,33],pipe:[6,20]},
  2207:{stack:[9,3],paving:[15,28,16,8]},2208:{stack:[4,3],brick:[33,75],paving:[22,59,16,8]},
  2209:{stack:[8,5],brick:[33,75],paving:[46,58,8,4],roll:[28,51]},
  2210:{paving:[25,6,16,8]},2211:{brick:[22,3],paving:[22,22,16,8]},
  2212:{brick:[5,10],roof:[8,6],paving:[37,19,16,8]},
  2213:{brick:[32,1],roof:[7,8],paving:[6,21,9,4],log:[32,32,2,2]},2214:{canopy:[17,5],post:[35,13]},
};

function frame(tiles,stage){
  return {label:labels[stage],sources:[2022,...new Set(tiles.map(([,,tile])=>sprites[tile][stage]).filter(Boolean))],
    materialGround:tiles.map(([x,z])=>[16*z,16*x,2022]),
    parts:()=>tiles.flatMap(([x,z,tile])=>tileParts(tile,stage,16*z,16*x)),
    material(name){
      const [tile,role]=name.split('-'),sprite=sprites[tile][stage];
      const [x,y,width=3,height=2]=patches[sprite][role];
      return {sprite,rect:[x,y,width,height]};
    }};
}

const description='Dvanáctidlaždicová papírna má zděné haly a krytý přístřešek, dvojice komínů, bílé role a sklady klád. Čtyři stavy zachovávají díly, které se během stavby kreslí jen jako holá zem. Odvrácené plochy používají materiály odpovídajícího zdrojového snímku.';
export const PAPER_MILL_TRACES={
  'industry-14':{category:1,name:'Papírna',description,fixedPreview:true,frames:states.map(stage=>frame(layout,stage))},
  ...Object.fromEntries([64,65,66,67,68,69,70,71].map(id=>[`industry-tile-${id}`,{
    category:1,name:`Papírna · díl ${id}`,description,fixedPreview:true,frames:states.map(stage=>frame([[0,0,id]],stage)),
  }])),
};
