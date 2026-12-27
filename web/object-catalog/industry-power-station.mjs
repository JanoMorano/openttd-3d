// GPL-2.0-only. Classic power station building stages and transformer sparks.
import {skinVisible} from './sprite-trace.mjs';

const layouts=[
  [[0,0,7],[1,0,9],[0,1,7],[1,1,8],[0,2,7],[1,2,8],[0,3,10],[1,3,10]],
  [[1,0,7],[2,0,7],[0,1,8],[1,1,8],[2,1,7],[0,2,9],[1,2,10],[2,2,9]],
  [[0,0,7],[1,0,7],[0,1,9],[1,1,8],[0,2,10],[1,2,9]],
].map(tiles=>tiles.map(([x,z,id])=>[16*x,16*z,id]));
const stages=[3,0,1,2],labels=['Základy','Otevřená stavba','Budovy a věže','Hotovo'];
const native={7:[2045,2046,2047,2047],8:[2048,2049,2050,2050],9:[2051,2052,2053,2053],10:[0,0,0,2054]};
const sparkOrigins=[[11,23],[11,11],[14,6],[13,3],[18,1],[15,0]];
const ink={
  7:[{foundation:[13,1]},{cooling:[34,16,5,6],rim:[20,2],interior:[22,6,6,3]},
    {cooling:[31,26,6,7],rim:[21,2,6,2],interior:[26,8,6,3]}],
  8:[{wall:[47,9]},{wall:[44,11]},{wall:[38,39,5,4],roof:[31,20,7,3],window:[44,30,3,2],
    pilaster:[45,23],stack:[19,28,5,7],lip:[19,5,6,4],inside:[21,2],annex:[11,39,5,3]}],
  9:[{wall:[23,7]},{wall:[22,9]},{wall:[24,11],roof:[10,4,7,3],radiator:[12,24,3,5],
    fin:[29,27,3,6],metal:[15,19,3,3]}],
  10:[{steel:[15,18,3,2],conductor:[19,4,4,2],ceramic:[2,29,2,8],base:[23,33,3,3]}],
};

function powerParts(tiles,stage,spark,load){
  const parts=[];
  for(const [x,z,id] of tiles){
    const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name:`${id}-${name}`,
      x0:x+x0,x1:x+x1,z0:z+z0,z1:z+z1,y0,y1,bottom:true});
    const bar=(name,[u,y,v],[a,b,c],width)=>parts.push({kind:'brace',name:`${id}-${name}`,
      from:[x+u,y,z+v],to:[x+a,b,z+c],width});
    const round=(name,u,v,profile,count=16)=>parts.push({kind:'loft',name:`${id}-${name}`,
      rings:profile.map(([h,r])=>Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return [x+u+r*Math.cos(a),h,z+v+r*Math.sin(a)];
      }))});

    if(id===7){
      if(stage===0)round('foundation',8,8,[[0,6.1],[.58,6.27]]);
      else{
        const height=stage===1?17.15:tiles.length===1?37.5:36.4;
        if(tiles.length===1&&stage>=2){
          round('cooling',8,8,[[0,7.55],[2.5,7.25],[18,5.05],[30,4.85],[36.8,5.65],
            [height,5.85],[height,5.27],[height-10.6,4.7]],32);
        }else round('cooling',8,8,[[0,6.4],[2.5,6.19],[height*.42,4.92],
          [height*.72,4.37],[height-.85,4.82],[height,5.13],[height,4.57],[height-10.6,4.02]],24);
      }
    }else if(id===8||id===9){
      const big=id===8;
      const registered=big&&tiles.length===1;
      const [x0,z0,x1,z1,h]=registered?[3.6,.65,11.8,11.05,20.6]:
        big?[1.58,2.52,14.18,11.8,27.7]:[3.51,4.07,12.41,12.67,14.75];
      if(stage<2){
        const top=stage===0?2.45:registered?19.5:big?21.5:h;
        for(const x of [x0,x1-.54])box('wall',x,0,z0,x+.54,top,z1);
        for(const z of [z0,z1-.53])box('wall',x0+.54,0,z,x1-.54,top,z+.53);
      }else{
        box('wall',x0,0,z0,x1,h,z1);
        parts.push({kind:'gable',name:`${id}-roof`,axis:registered?'z':'x',m:registered?(x0+x1)/2:z+(z0+z1)/2,x0:x+x0-.19,x1:x+x1+.19,
          z0:z+z0-.21,z1:z+z1+.21,eaves:h,ridge:h+(big?2.1:3.85),bottom:true});
        if(big){
          if(registered){
            round('stack',12,13.8,[[0,1.93],[44,1.93]]);
            round('lip',12,13.8,[[44,1.93],[52.6,1.93],[52.6,1.56],[49.4,1.56]]);
            box('annexWall',1.25,0,9.95,7.85,13,15.2);
            parts.push({kind:'gable',name:'8-annex',axis:'x',m:12.58,x0:1.1,x1:8,
              z0:9.8,z1:15.3,eaves:13,ridge:14.6,bottom:true});
            for(const u of [x0,x1])for(let v=1.6;v<11;v+=2){
              box('pilaster',u-.11,1,v,u+.11,h,v+.3);
              box('window',u-.06,6,v+.54,u+.06,15,v+1.41);
            }
            continue;
          }
          const cx=9.45,cz=13.42;
          round('stack',cx,cz,[[0,1.95],[1.8,1.98],[2.28,1.63],[10,1.5],[39,1.22],[50.8,1.14]]);
          round('lip',cx,cz,[[50.8,1.14],[50.85,1.32],[55.2,1.32],[55.2,.95],[52.4,.93]]);
          box('wall',1.85,0,11.77,7.23,9.3,15.1);
          parts.push({kind:'gable',name:'8-annex',axis:'x',m:z+13.44,x0:x+1.7,x1:x+7.37,
            z0:z+11.64,z1:z+15.24,eaves:9.3,ridge:11.2,bottom:true});
          for(const d of [z0,z1]){
            for(let u=x0+.72;u<x1-.65;u+=1.98)
              box('pilaster',u,1.5,d-.17,u+.31,h,d+.17);
            for(let u=x0+1.21;u<x1-1.5;u+=1.98)
              box('window',u,8.65,d-.067,u+.84,20.16,d+.067);
          }
          for(const u of [x0,x1])for(let v=z0+1.05;v<z1-1.6;v+=1.98){
            box('pilaster',u-.17,1.5,v,u+.17,h,v+.31);
            box('window',u-.067,8.65,v+.49,u+.067,20.16,v+1.33);
          }
        }else{
          for(const u of [6.15,8.2,10.25]){
            box('radiator',u,0,12.66,u+1.35,7.37,14.57);
            box('metal',u-.06,7.22,12.5,u+1.42,7.55,14.68);
            for(let y=.58;y<6.95;y+=.84)box('radiator-fin',u-.13,y,14.46,u+1.46,y+.28,14.91);
          }
        }
      }
    }else if(stage===3){
      if(tiles.length===1){
        for(const u of [3.5,6.5,9.5,13])for(const v of [2.75,13.75]){
          const rings=[[0,.45]];
          for(let y=1;y<=15;y+=2)rings.push([y-.6,.83],[y,.51]);
          round('ceramic',u,v,rings,10);
          bar('steel',[u,15,v],[u,28,v],.46);
          if(v===2.75){
            for(const h of [20,28])bar('steel',[u,h,v],[u,h,13.75],.5);
            bar('conductor',[u,28,v],[u,31,7.5],.53);
            bar('conductor',[u,31,7.5],[u,28,13.75],.53);
          }
        }
        for(const v of [2.75,13.75])for(const h of [20,28])
          bar('steel',[3.5,h,v],[13,h,v],.72);
        for(const v of [6,12])box('base',5.5,0,v,8.5,9,v+2.6);
      }else{
      for(const u of [3.2,7.9,12.56])for(const v of [3.42,9.17,13.15]){
        round('steel',u,v,[[0,.43],[1,.43]],8);
        const rings=[[1,.28]];
        for(let y=2.1;y<=10.5;y+=1.08)rings.push([y-.19,.64],[y,.35]);
        round('ceramic',u,v,rings,8);
        bar('steel',[u,10.5,v],[u,16.3,v],.24);
      }
      for(const v of [6.1,10.85])box('base',5.4,0,v,7.25,4.1,v+1.72);
      for(const u of [3.2,7.9,12.56])bar('steel',[u,16.3,3.42],[u,16.3,13.15],.137);
      for(const v of [3.42,9.17,13.15])bar('steel',[3.2,16.3,v],[12.56,16.3,v],.115);
      for(const v of [3.42,9.17,13.15]){
        bar('steel',[3.2,12.6,v],[12.56,12.6,v],.14);
        bar('conductor',[3.2,16.3,v],[4.3,20.4,v],.26);
        bar('conductor',[4.3,20.4,v],[11.3,20.4,v],.26);
        bar('conductor',[11.3,20.4,v],[12.56,16.3,v],.26);
      }
      for(const u of [4.3,7.9,11.3])bar('conductor',[u,20.4,3.42],[u,20.4,13.15],.26);
      }
      if(spark){
        const sprite=load(spark),[dx,dy]=sparkOrigins[spark-2055],[left,top]=sprite.meta.offset;
        for(let sy=0;sy<sprite.height;sy++)for(let sx=0;sx<sprite.width;sx++){
          if(sprite.rgba[(sy*sprite.width+sx)*4+3]!==255)continue;
          const u=(-23+dx+left+sx+.5)/4,screenY=(tiles.length===1?-22:-27)+dy+top+sy+.5;
          const a=8+u,v=8-u,y=a+v-screenY;
          box(`spark-${sx}-${sy}`,a-.155,y-.34,v-.155,a+.155,y+.34,v+.155);
        }
      }
    }
  }
  return parts;
}

// Use arc length on the hidden half. Screen-space UVs collapse to a
// single column where the sightline grazes the curved shell.
function coolingSkin(face,band,source,owners){
  const [a,b,c,d]=face.corners,width=10,height=Math.max(4,Math.ceil(Math.abs(c[1]-b[1])*6));
  const rgba=Buffer.alloc(width*height*4);
  for(let j=0;j<height;j++)for(let i=0;i<width;i++){
    const u=(i+.5)/width,v=(j+.5)/height;
    const [x,y,z]=a.map((p,k)=>u>=v?p+(u-v)*(b[k]-p)+v*(c[k]-p):p+u*(c[k]-p)+(v-u)*(d[k]-p));
    const col=Math.floor(21+2*(x-z)),row=Math.floor(29+x+z-y);
    let index=row*source.width+col;
    if(owners[index]!==face){
      const arc=Math.atan2(x-z,Math.abs(x+z-16))/(Math.PI/2);
      const sx=Math.round(21+arc*11);
      const sy=band===6?4+Math.floor(v*5):band===5?12:Math.round(14+(37.5-y)*.94);
      index=sy*source.width+sx;
    }
    source.rgba.copy(rgba,(j*width+i)*4,index*4,index*4+4);
  }
  return {width,height,rgba};
}

function frame(tiles,stage,prefix='',spark=0){
  const sources=[...new Set([3924,...tiles.map(([,,id])=>native[id][stage]).filter(Boolean),...(spark?[spark]:[])])];
  const id=tiles[0][2];
  const drawing=tiles.length===1&&stage>=2&&native[id][stage]?{
    7:{sprite:2047,left:-21,top:-29,centre:()=>[8,8],radial:coolingSkin},
    8:{sprite:2050,left:-28,top:-29,centre:name=>name==='8-stack'||name==='8-lip'?[12,13.8]:
      name.startsWith('8-annex')?[4.55,12.55]:[7.7,5.85],
      endWall:{map:(x,y)=>[11.8,y,.65+(x-3.6)*10.4/8.2],parts:['8-wall','8-pilaster','8-window']}},
    10:{sprite:2054,left:-23,top:-22,centre:()=>[8.25,8.25]},
  }[id]:undefined;
  return {label:spark?`Jiskra · snímek ${spark-2054}`:prefix+labels[stage],sources,drawing,
    materialGround:tiles.map(([x,z])=>[x,z,3924]),parts:load=>powerParts(tiles,stage,spark,load),
    material:(name,_normal,face)=>{
      const [id,part,q,w]=name.split('-');
      if(part==='spark')return {sprite:spark,rect:[Number(q),Number(w),1,1]};
      let role=part==='annexWall'?'wall':part;
      if(name==='7-cooling'){
        if(face.startsWith('7-cooling-cap-')||face.startsWith('7-cooling-band-6-'))role='interior';
        else if(face.startsWith('7-cooling-band-5-'))role='rim';
      }else if(name==='8-lip'&&(face.startsWith('8-lip-band-3-')||face.startsWith('8-lip-cap-')))role='inside';
      else if(name==='9-radiator-fin')role='fin';
      const [a,b,width=2,height=2]=ink[id][id==='10'?0:Math.min(stage,2)][role];
      return {sprite:native[id][stage],rect:[a,b,width,height]};
    }};
}

const description='Elektrárna má tři nativní sestavy. Chladicí věže se rozšiřují u základny, zužují uprostřed a nahoře mají otevřené hrdlo. Na strojovně je samostatný komín. Dokončený transformátor má izolátory i horní rámy. Jiskry 2055–2060 používají původní pixely na malých prostorových dílech.';

function annexParts(){
  const parts=[];
  const box=(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0,y0,z0,x1,y1,z1,bottom:true});
  parts.push({kind:'gable',name:'9-roof',axis:'x',m:3.73,x0:.53,x1:7.78,z0:.58,z1:6.88,
    eaves:13.6,ridge:13.72,bottom:true});
  box('9-fascia',.62,8.65,.66,7.63,13.58,6.81);
  box('9-back',.62,0,.66,1.2,8.65,6.81);
  box('9-post',2.02,0,6.23,2.51,8.65,6.81);
  box('9-far-post',7.05,0,.66,7.48,8.65,1.12);
  for(const [unit,z0,z1] of [[0,7.46,10.17],[1,4.7,7.32],[2,3.14,4.55]]){
    box(`9-radiator-${unit}`,8.95,0,z0,12.65,11.38,z1);
    parts.push({kind:'frustum',name:`9-cover-${unit}`,x0:8.95,x1:12.65,z0,z1,y0:11.38,
      X0:9.42,X1:11.74,Z0:z0+.12,Z1:z1-.12,y1:13.24});
    for(let i=0;i<5;i++){
      const y=.32+2.12*i;
      box(`9-fin-${unit}-${i}`,12.65,y,z0+.05,13.83,y+1.2,z1-.07);
    }
    box(`9-fin-head-${unit}`,12.63,9.81,z0+.09,13.68,12.82,z1-.09);
  }
  return parts;
}

function finishAnnexTextures(faces,source){
  const [left,top]=source.meta.offset,frame={left,top,width:source.width,height:source.height};
  const metalCurve=[[17,19],[18,18],[11,26],[20,23],[14,22],[15,19],[14,22],[20,23]];
  const copyPixel=(rgba,at,[x,y])=>{
    const from=(y*source.width+x)*4;
    source.rgba.copy(rgba,at,from,from+4);
  };
  for(const face of faces){
    const part=face.part;
    const cover=part.startsWith('9-cover-'),cabinet=part.startsWith('9-radiator-'),fin=part.startsWith('9-fin-');
    const fascia=part==='9-fascia',roof=part==='9-roof'&&face.kind.includes('-roof-z');
    if((!cover&&!cabinet&&!fin&&!fascia&&!roof)||face.normal[1]<-.9)continue;
    const visible=face.seen&&skinVisible(face,faces,source,frame).rgba;
    const {width,height}=face.texture,rgba=Buffer.from(face.texture.rgba);
    const [a,b,c,d]=face.corners;
    for(let ty=0;ty<height;ty++)for(let tx=0;tx<width;tx++){
      const at=(ty*width+tx)*4;
      const [r,g,blue]=visible?visible.subarray(at,at+3):[0,0,0];
      if(visible?.[at+3]&&(!cover||Math.max(r,g,blue)-Math.min(r,g,blue)<15))continue;
      const u=(tx+.5)/width,v=(ty+.5)/height;
      const [x,y,z]=a.map((start,axis)=>u>=v?start+(u-v)*(b[axis]-start)+v*(c[axis]-start)
        :start+u*(c[axis]-start)+(v-u)*(d[axis]-start));
      const along=Math.floor((x+z)*3);
      let donor;
      if(cover){
        const band=Math.max(0,Math.min(metalCurve.length-1,Math.floor((x-8.95)*2)));
        donor=metalCurve[band];
      }else if(cabinet)donor=[11+along%6,25+Math.floor(y*2)%4];
      else if(fin)donor=[22+along%2+(along%4>=2?4:0),27];
      else if(fascia)donor=y>=12.4?[18+along%6,11]:[4+along%7,13+Math.floor(y*2)%2];
      else donor=[9+Math.floor(x*3)%8,3+Math.floor(Math.abs(z-3.73)*2)%3];
      copyPixel(rgba,at,donor);
    }
    face.texture={...face.texture,rgba};
  }
}

function finishedAnnex(){
  const swatch=name=>[2053,...(name.includes('fin')?[23,26]:name.includes('cover')?[14,21]:
    name.includes('radiator')?[11,24]:name==='9-roof'?[10,4]:[7,12])];
  return {label:'Hotovo · otevřený přístřešek',sources:[3924,2053],ground:3924,sprite:2053,
    samplePixelCells:true,uvDensity:8,parts:annexParts,
    faceSwatch:q=>q.normal[1]<-.9?swatch(q.part):null,
    swatches:Object.fromEntries(annexParts().map(({name})=>[name,swatch(name)])),
    refineSurfaceTextures:finishAnnexTextures};
}

export const POWER_STATION_TRACES={
  'industry-1':{category:1,name:'Elektrárna',description,fixedPreview:true,
    frames:layouts.flatMap((tiles,i)=>stages.map(stage=>frame(tiles,stage,`Sestava ${i+1} · `)))},
};
const tileNotes={
  7:'Stavy 2045 a 2046 předcházejí věži 2047. V 0° je plášť registrovaný od (−21, −29). V 90° a 270° se stínování potkává na obvodu, v 180° je zrcadlené. Vnitřek hrdla čerpá jen z odpovídajícího pásu nebo ze vzorku otvoru.',
  8:'Po stavebních stavech 2048 a 2049 určuje sprite 2050 od (−28, −29) střechu, přístavek a dutý komín. Podle House‑4 je komín oddělený. Pro 90° a 270° se pláště otáčejí kolem vlastních os, na zadní štít v 180° pokračují okna a pilastry z dlouhé fasády podle House‑7.',
  9:'Sprity 2051 a 2052 určují rané stavební stavy. Přístřešek a tři skříně jsou prostorové, ukotvené podle 2053. Po vzoru House‑7 zůstaly známé plochy zaregistrované ke spritu. Zakrytá místa na krytech sledují souvislou řadu původních odstínů v ose skříně. Plechu, žebrům, čelu přístřešku a krytině patří vlastní zdrojové výřezy.',
  10:'Poloha izolátorů vychází z řad spritu 2054 od (−23, −22). Při 90° a 270° jsou vidět příčné vodiče. Pro 180° je odvozený protější rám podle House‑7. Jiskry 2055–2060 mají vlastní pixely. Obrys mezer mezi vodiči zůstává přibližný.',
};
for(let id=7;id<=10;id++){
  const tiles=[[0,0,id]],sparks=Array.from({length:6},(_,i)=>2055+i);
  POWER_STATION_TRACES[`industry-tile-${id}`]={category:1,name:`Elektrárna · díl ${id}`,description:tileNotes[id],
    fixedPreview:true,extraSprites:id===10?sparks:[],frames:id===10?
      [frame(tiles,3),frame(tiles,0),...sparks.map(spark=>frame(tiles,3,'',spark))]:
      id===9?[finishedAnnex(),frame(tiles,0),frame(tiles,1)]:[2,0,1].map(stage=>frame(tiles,stage))};
}
