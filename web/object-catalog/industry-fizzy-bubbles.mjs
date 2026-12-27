// GPL-2.0-only. Toyland fizzy drinks and the bubble production machinery.
const drinkLayout=[[0,0,156],[16,0,157],[0,16,158],[16,16,159]];
const bubbleLayout=[
  [0,0,163],[16,0,160],[0,16,163],[16,16,161],[0,32,163],[16,32,162],
  [32,0,163],[48,0,160],[32,16,163],[48,16,161],[32,32,163],[48,32,162],
];
const drinkNative={156:[0,0,0],157:[0,0,4740],158:[0,4739,4742],159:[4737,4738,4741]};
const bubbleNative={160:4743,161:4744,162:4745,163:0};
const drinkLabels=['Mince a základna','Plechovka a sklenice','Hotovo · výčep'];

function partsAt(x,z,parts){
  return {
    box:(name,x0,y0,z0,x1,y1,z1)=>parts.push({kind:'box',name,x0:x+x0,x1:x+x1,
      z0:z+z0,z1:z+z1,y0,y1,bottom:true}),
    round:(name,cx,cz,profile,count=12)=>parts.push({kind:'loft',name,rings:profile.map(([y,r])=>
      Array.from({length:count},(_,i)=>{
        const a=i/count*2*Math.PI;
        return [x+cx+r*Math.cos(a),y,z+cz+r*Math.sin(a)];
      }))}),
    beam:(name,[u,y,v],[a,b,c],width)=>parts.push({kind:'brace',name,from:[x+u,y,z+v],to:[x+a,b,z+c],width}),
  };
}

function fizzyParts(tiles,stage,offsetX,offsetZ){
  const active=new Set(tiles.map(([,,id])=>id)),parts=[];
  const {box,round,beam}=partsAt(-offsetX,-offsetZ,parts);
  if(active.has(159)){
    if(stage===0){
      round('159-base',21.1,18.05,[[0,5.25],[.8,5.25],[1.1,4.7]]);
      const rings=[18.2,19.36].map(z=>Array.from({length:16},(_,i)=>{
        const a=i/16*2*Math.PI;
        return [21.1+4.4*Math.cos(a)-offsetX,10.05+9.4*Math.sin(a),z-offsetZ];
      }));
      parts.push({kind:'loft',name:'159-coin',rings});
    }else{
      round('159-metal',21.1,18.05,[[0,8.35],[1.46,9.12],[3.32,9.53]],20);
      round('159-can',21.1,18.05,[[3.32,9.53],[68.1,9.53]],20);
      round('159-metal',21.1,18.05,[[68.1,9.53],[72.75,9.45],[79.85,7.97],[82.1,7.72],[82.1,7.11],[79.84,7.08]],20);
      box('159-pull',19.95,79.8,15.36,22.4,80.34,19.44);
    }
  }
  if(active.has(157)&&stage===2){
    box('157-post',28.63,0,7.22,29.03,9.02,7.58);
    box('157-sign',26.77,7.14,7.23,31.02,13.18,7.51);
  }
  if(active.has(158)&&stage>0){
    const cx=11.15,cz=27.35;
    for(let i=0;i<8;i++){
      const a=i*Math.PI/4,b=(i+1)*Math.PI/4;
      const point=(angle,r,y)=>[cx+r*Math.cos(angle),y,cz+r*Math.sin(angle)];
      beam('158-glass',point(a,1.71,10),point(b,1.71,10),.12);
      beam('158-glass',point(a,.87,0),point(b,.87,0),.12);
      if(i%2===0)beam('158-glass',point(a,.87,0),point(a,1.71,10),.077);
    }
    if(stage===2){
      round('158-liquid',cx,cz,[[.15,.84],[7.2,1.42],[7.4,1.41]]);
      round('158-tap',cx,cz,[[12.6,.38],[20.15,1],[39.8,.73],[42.15,1.27],[44.2,.92]]);
      beam('158-tap',[12,31.45,25.9],[16.4,36.1,23.1],.71);
      beam('158-handle',[10.1,46.6,27.35],[12.72,43.85,27.35],.44);
      beam('158-liquid',[cx,7.65,cz],[cx,13.22,cz],.19);
    }
  }
  return parts;
}

function fizzyPaint(stage,name,[nx,ny,nz]){
  const [tile,role]=name.split('-'),sprite=drinkNative[tile][stage];
  if(role==='base')return {sprite,rect:[29,31,3,2]};
  if(role==='coin')return {sprite,rect:[29,9,3,3]};
  if(role==='can'){
    const band=(Math.atan2(nz,nx)+Math.PI*2+.23)%Math.PI;
    return {sprite,rect:[9+Math.round(30*band/Math.PI),29,5,50]};
  }
  if(role==='metal')return {sprite,rect:ny>.28?[23,7,9,6]:[28,22,4,3]};
  if(role==='pull')return {sprite,rect:[39,4,2,2]};
  const samples={post:[16,0],sign:[2,4],glass:stage===1?[2,1]:[16,50],tap:[2,1],handle:[2,1],liquid:[8,44]};
  return {sprite,rect:[...samples[role],role==='sign'?14:1,role==='sign'?9:1]};
}

function drinkFrame(tiles,stage,x=0,z=0){
  return {label:drinkLabels[stage],sources:[4676,...tiles.map(([,,id])=>drinkNative[id][stage]).filter(Boolean)],
    materialGround:tiles.map(([x,z])=>[x,z,4676]),parts:()=>fizzyParts(tiles,stage,x,z),
    material:(name,normal)=>fizzyPaint(stage,name,normal)};
}

function bubbleParts(tiles,done){
  const parts=[];
  if(done)for(const [x,z,id] of tiles){
    const {round,beam}=partsAt(x,z,parts);
    function tube(u,v,h){
      for(let j=0;j<4;j++){
        const a=j/4*2*Math.PI;
        round(`${id}-foot`,u+1.3*Math.cos(a),v+1.3*Math.sin(a),[[0,.44],[4.6,.54],[8.8,.44]],8);
      }
      round(`${id}-shaft`,u,v,[[4.5,1.58],[6.6,1.76],[h-4.1,1.76],[h-2.65,1.67]]);
      round(`${id}-rim`,u,v,[[h-3.1,1.68],[h,1.74],[h,1.33],[h-3.65,1.3]]);
      const spring=Array.from({length:13},(_,i)=>{
        const a=i/12*Math.PI*4;
        return [u+1.55*Math.cos(a),h+.3+i*.265,v+1.55*Math.sin(a)];
      });
      for(let i=1;i<spring.length;i++)beam(`${id}-spring`,spring[i-1],spring[i],.13);
    }
    if(id===161){
      tube(5.15,7.4,65.6);tube(10.47,11.31,55.8);
    }else if(id===162){
      tube(9.43,5.01,62);tube(13.45,9.15,54.1);
      round('162-foot',3.3,10.7,[[0,1.89],[.72,2.25],[3.1,2.17]]);
      round('162-foot',3.3,10.7,[[21.2,2.04],[24.4,2.04],[25.04,1.55]]);
      for(let i=0;i<6;i++){
        const a=i/6*2*Math.PI,u=3.3+1.83*Math.cos(a),v=10.7+1.83*Math.sin(a);
        beam('162-glass',[u,3.1,v],[u,21.2,v],.067);
      }
      round('162-funnel',3.3,10.7,[[24.8,1.2],[48.7,1.21],[60.1,2.48],[65.1,3.27],[65.1,2.77],[50.5,1.02]]);
    }
  }
  return parts;
}

function bubbleFrame(tiles,done){
  const ground=tiles.map(([x,z,id])=>[x,z,id===161||id===163?4676:4675]);
  const above=done?tiles.map(([,,id])=>bubbleNative[id]).filter(Boolean):[];
  return {label:done?'Hotovo · nádrže a trychtýře':'Holý podklad',
    sources:[...new Set([...ground.map(t=>t[2]),...above])],materialGround:ground,parts:()=>bubbleParts(tiles,done),
    material:name=>{
      const [id,role]=name.split('-'),from=Number(id)===161;
      const paint=from?{foot:[36,72],shaft:[36,15],rim:[22,11],spring:[8,76]}:
        {foot:[8,59],shaft:[50,29],rim:[59,26],spring:[41,44],glass:[19,76],funnel:[10,2]};
      return {sprite:bubbleNative[id],rect:[...paint[role],1,1]};
    }};
}

const drink='Sodovkárna má nativní čtyři dlaždice a tři stavy. Mince se vystřídá s plechovkou, ke které přibude kohout a plná sklenice. Víčko má zapuštěný střed a samostatné otevírátko. Modrý potisk je rozložený na obvod ze spritu 4738 nebo 4741. Zadní strana přebírá vzorek z viditelné strany.';
const bubble='Generátor bublin má dva výrobní pásy na dvanácti nativních dlaždicích. Podklad přejde ve válce s kovovými pružinami, otevřené trychtýře a průhledné válce naznačené tenkými okraji. Sprity 4746 a 4747 jsou v tomto zdrojovém exportu průhledné, proto polohy bubliny nejsou součástí tohoto návrhu.';
const stages=[2,0,1];
export const FIZZY_BUBBLE_TRACES={
  'industry-33':{category:1,name:'Sodovkárna',description:drink,sourceClimate:3,fixedPreview:true,
    frames:stages.map(stage=>drinkFrame(drinkLayout,stage))},
  'industry-34':{category:1,name:'Generátor bublin',description:bubble,sourceClimate:3,fixedPreview:true,
    frames:[true,false].map(done=>bubbleFrame(bubbleLayout,done))},
};
for(const [x,z,id] of drinkLayout){
  FIZZY_BUBBLE_TRACES[`industry-tile-${id}`]={category:1,name:`Sodovkárna · díl ${id}`,description:drink,
    sourceClimate:3,fixedPreview:true,frames:(id===156?[0]:id===157?[2,0]:stages).map(stage=>drinkFrame([[0,0,id]],stage,x,z))};
}
for(const id of [160,161,162,163]){
  FIZZY_BUBBLE_TRACES[`industry-tile-${id}`]={category:1,name:`Generátor bublin · díl ${id}`,description:bubble,
    sourceClimate:3,fixedPreview:true,frames:(id===163?[false]:[true,false]).map(done=>bubbleFrame([[0,0,id]],done))};
}
