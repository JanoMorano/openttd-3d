// GPL-2.0-only. Vehicles: one shape, textured from the eight native views.
//   node vehicle.mjs prep <engine-N> <dir>              native views with a ground grid
//   node vehicle.mjs fit  <engine-N> <dir> <shape.json>  write views{} so that every view's box matches the drawing
//   node vehicle.mjs view <engine-N> <dir> <shape.json> [loaded]
// Shape: {parts:[...as in shape.mjs, free is implied], views?:{"<d>":{scale:[across,up,along],shift:[sx,sy]}},
//         use?:{"<part name>":[d,...]}}  coordinates: x across (0 = middle), y up from the
// rail or road, z along with the nose towards -z. Parts may carry rear/fill patches [d,x,y,w,h]
// or a list of them, one per view; paint:[d,x,y] gives all faces of the part that one native pixel.
// Views d=0..7 are the game's directions N,NE,E,SE,S,SW,W,NW. The drawings are not
// one consistent projection, so every view has its own scale and shift: it only
// says where the texture is read, never how the finished model looks.
import {readFileSync,writeFileSync,mkdirSync} from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {sceneMeshes} from './scene.mjs';
import {engineClimates,engineKey} from './engine-climates.mjs';

const root=fileURLToPath(new URL('../../..',import.meta.url));
const list=(file,name)=>readFileSync(root+file,'utf8').match(new RegExp(name+'\\[\\]\\s*=\\s*\\{([\\s\\S]*?)\\};'))[1].replace(/\/\/[^\n]*/g,'').match(/0x[\da-f]+|\d+/gi).map(Number);
const once=f=>{let v;return ()=>v??=f();};
const tables=once(()=>({
  engines:new Map(JSON.parse(readFileSync(root+'models/v2/OBJECT-CATALOG-20261101/all-export-10/engines.json')).map(e=>[e.id,e])),
  train:['base','and','add'].map(k=>list('src/table/train_sprites.h','_engine_sprite_'+k)),full:list('src/table/train_sprites.h','_wagon_full_adder'),
}));
/** The eight sprites of an engine in direction order; road vehicles, ships and aircraft from their catalog row. */
export function vehicleSprites(id,{loaded=false,row}={}){
  const e=tables().engines.get(engineKey(id).engine);
  if(e.type===0){const [b,m,a]=tables().train,i=e.image;return Array.from({length:8},(_,d)=>b[i]+((d+a[i])&m[i])+(loaded?tables().full[i]:0));}
  const first=Math.min(...row.sprites.map(s=>s.id).filter((_,i)=>i<16)),ids=row.sprites.map(s=>s.id).sort((a,b)=>a-b),later=ids.filter(n=>n>=first+8);
  const base=loaded&&later.length>=8?later[0]:first;
  return Array.from({length:8},(_,d)=>base+d);
}
const C=8;
/** Vehicle coordinates to the camera frame of view d, and the plain model frame. */
const pose=(d,{scale:[sx,sy,sz]=[1,1,1],shift:[dx,dy]=[0,0]}={})=>{
  const a=(d-1)*Math.PI/4,c=Math.cos(a),s=Math.sin(a);
  // A screen shift (dx,dy) is a step along the ground.
  const u=(dy+dx/2)/2,v=(dy-dx/2)/2;
  return ([x,y,z])=>{const X=x*sx,Z=z*sz;return [C+X*c-Z*s+u,y*sy,C+X*s+Z*c+v];};
};
const unpose=(d,{scale:[sx,sy,sz]=[1,1,1],shift:[dx,dy]=[0,0]}={})=>{
  const a=(d-1)*Math.PI/4,c=Math.cos(a),s=Math.sin(a),u=(dy+dx/2)/2,v=(dy-dx/2)/2;
  return ([x,y,z])=>{const X=x-C-u,Z=z-C-v;return [C+(X*c+Z*s)/sx,y/sy,C+(-X*s+Z*c)/sz];};
};
const normal=f=>{const n=[0,0,0];f.forEach((p,i)=>{const q=f[(i+1)%f.length];n[0]+=(p[1]-q[1])*(p[2]+q[2]);n[1]+=(p[2]-q[2])*(p[0]+q[0]);n[2]+=(p[0]-q[0])*(p[1]+q[1]);});const l=Math.hypot(...n)||1;return n.map(v=>v/l);};
const EYE=[1,.816,1].map(v=>v/Math.hypot(1,.816,1));
const mirror=[0,7,6,5,4,3,2,1];

/** Recipe frame of a vehicle; every face takes its picture from the view that faces it most. */
export function vehicleRecipe(shape,sprites){
  const parts=[];for(const [key,faces] of sceneMeshes({parts:shape.parts.map(p=>({...p,free:true}))}))parts.push({name:key.split('|')[3],faces});
  const merged=Object.entries(Object.groupBy(parts,p=>p.name)).map(([name,l])=>({name,faces:l.flatMap(p=>p.faces)}));
  const views=Array.from({length:8},(_,d)=>shape.views?.[d]??{}),best=new Map();
  for(const {name,faces} of merged)faces.forEach((f,i)=>{
    const allowed=shape.use?.[name]??[0,1,2,3,4,5,6,7];let top=-Infinity,at=allowed[0];
    for(const d of allowed){
      const n=normal(f.map(pose(d,{})));let score=n[0]*EYE[0]+n[1]*EYE[1]+n[2]*EYE[2];
      score-=d%2?0:.04; // the axis views are drawn more carefully foreshortened
      if(score>top+1e-6){top=score;at=d;}
    }
    best.set(`${name}-f${i}`,at);
  });
  const patches=(list,d)=>{const q=[list??[]].flat().length?(Array.isArray(list[0])?list:[list]).find(q=>q[0]===d):null;return q?Array.from({length:16},(_,i)=>[q[1]+i%4%q[3],q[2]+(i>>2)%q[4]]):null;};
  const painted=new Map(shape.parts.filter(p=>p.paint).map(p=>[p.name,p.paint]));
  const components=[...new Set(best.values())].sort().map(d=>{
    const to=pose(d,views[d]),surfaceSwatches={},surfaceFill={};
    for(const p of shape.parts){const r=patches(p.rear,d),f=patches(p.fill,d);if(r)surfaceSwatches[p.name]={pixels:r};if(f)merged.find(m=>m.name===p.name).faces.forEach((_,i)=>surfaceFill[`${p.name}-f${i}`]=f);}
    const own=new Set([...best].filter(([,v])=>v===d).map(([k])=>k));
    return {view:d,layers:[[sprites[d],C,C]],anchor:[0,0],uvDensity:8,samplePixelCells:true,holes:'ground',read:()=>({}),surfaceSwatches,surfaceFill,
      faceSwatch:q=>{const p=painted.get(q.kind.replace(/-f\d+$/,''));return p&&[sprites[p[0]],p[1],p[2]];},
      parts:()=>merged.map(({name,faces})=>({kind:'mesh',name,faces:faces.map(f=>f.map(to))})),
      keep:q=>own.has(q.kind),place:unpose(d,views[d])};
  });
  return {components,sources:[...new Set(sprites)]};
}
export {pose,mirror};

/** A finished model turned and scaled like native view d, in a frame around the vehicle's origin. */
export const turned=(model,d,view,nose=1)=>{const to=pose(d,view);return {...model,parts:model.parts.map(p=>({...p,positions:p.positions.map(([x,y,z])=>{const [X,Y,Z]=to([nose*(x*16-C),y,nose*(z*16-C)]);return [(X-C)/16,Y,(Z-C)/16];})}))};};

/** Catalog rows of the vehicles in models/vehicles.json; there the nose points at the viewer. */
export function vehicleTraces(){
  const out={},file=n=>JSON.parse(readFileSync(new URL('./models/'+n,import.meta.url))),NAMES=['Mírné','Arktické','Subtropické','Hračkové'],rows=new Map();
  const facing=r=>({...r,components:r.components.map(c=>({...c,place:p=>{const [x,y,z]=c.place(p);return [2*C-x,y,2*C-z];}}))});
  for(const drawing of file('vehicles.json'))for(const [engine,climate] of drawing.uses){
    if(!rows.has(engine))rows.set(engine,new Map());
    const l=rows.get(engine);if(!l.has(drawing))l.set(drawing,[]);l.get(drawing).push(climate);
  }
  for(const [engine,drawings] of rows){
    const all=[...drawings].map(([drawing,climates])=>({drawing,climates:climates.sort()})).sort((a,b)=>a.climates[0]-b.climates[0]);
    if(all[0].climates[0]!==engineClimates(engine)[0])continue; // its own picture is not modelled yet
    const frames=all.flatMap(({drawing:{id,sprites,loaded,loadedShape},climates})=>{
      const where=all.length>1?climates.map(c=>NAMES[c]).join(', ').toLowerCase()+' podnebí':'',dot=where&&' · ',sourceClimate=climates[0];
      return [{label:loaded?where+dot+'prázdné':where||'vozidlo',sourceClimate,...facing(vehicleRecipe(file(`vehicle-${id}.json`),sprites))},
        ...(loaded?[{label:where+dot+'naložené',sourceClimate,...facing(vehicleRecipe(file(`vehicle-${loadedShape??id}.json`),loaded))}]:[])];
    }).map(f=>({...f,label:f.label[0].toUpperCase()+f.label.slice(1)}));
    const {category,description}=all[0].drawing;
    out['engine-'+engine]={category,fixedPreview:true,sourceClimate:all[0].climates[0],sources:frames[0].sources,description,frames,
      extraSprites:[...new Set(frames.filter(f=>f.sourceClimate===all[0].climates[0]).flatMap(f=>f.sources))]};
  }
  return out;
}

if(process.argv[1]===fileURLToPath(import.meta.url)){
  const {rowSprite}=await import('./fit-shape.mjs'),{render}=await import('../iso-render.mjs'),{encodePNG}=await import('../png-rgba.mjs');
  const [cmd,id,dir,file,flag]=process.argv.slice(2);
  if(cmd==='install'){
    // vehicle.mjs install vehicles <jobs.json>: [{id,shape,loadedShape?,description}]
    const E=[...tables().engines.values()],rows=new Map(JSON.parse(readFileSync(root+'models/v2/OBJECT-CATALOG-20261101/all-export-10/catalog.json')).rows.map(r=>[r.id,r])),models=root+'web/object-catalog/blender/models/';
    let all=[];try{all=JSON.parse(readFileSync(models+'vehicles.json'));}catch{}
    for(const {id,shape,loadedShape,description} of JSON.parse(readFileSync(dir))){
      const own=engineKey(id),e=tables().engines.get(own.engine),row=rows.get(own.row),sprites=vehicleSprites(id,{row}),full=vehicleSprites(id,{row,loaded:true}),differs=full.some((n,d)=>n!==sprites[d]);
      const look=key=>[...sprites,...full].map(n=>{const q=rowSprite(key,n);return q.meta.offset+q.rgba.toString('base64');}).join(),mine=look(id);
      // All engines and climates that show exactly these pixels.
      const uses=E.filter(o=>o.type===e.type&&o.image===e.image).flatMap(o=>engineClimates(o.id).map(c=>[o.id,c])).filter(([n,c])=>look(`engine-${n}@${c}`)===mine);
      for(const [n,from] of [[id,shape],...(loadedShape?[[id+'-loaded',loadedShape]]:[])]){const s=JSON.parse(readFileSync(from));writeFileSync(`${models}vehicle-${n}.json`,`{"use":${JSON.stringify(s.use??{})},\n"views":${JSON.stringify(s.views)},\n"parts":[\n ${s.parts.map(p=>JSON.stringify(p)).join(',\n ')}\n]}\n`);}
      if(differs&&!loadedShape)console.log('no loaded shape',id);
      const entry={id,uses,category:3+e.type,sprites,...(differs&&loadedShape?{loaded:full,loadedShape:id+'-loaded'}:{}),description},at=all.findIndex(o=>o.id===id);
      if(at<0)all.push(entry);else all[at]=entry;
    }
    writeFileSync(models+'vehicles.json','[\n '+all.map(o=>JSON.stringify(o)).join(',\n ')+'\n]\n');console.log(all.length,'drawings,',new Set(all.flatMap(o=>o.uses.map(u=>u[0]))).size,'vehicles');process.exit();
  }
  mkdirSync(dir,{recursive:true});
  const row=JSON.parse(readFileSync(root+'models/v2/OBJECT-CATALOG-20261101/all-export-10/catalog.json')).rows.find(r=>r.id===engineKey(id).row);
  const loaded=flag==='loaded',ids=vehicleSprites(id,{loaded,row}),load=n=>rowSprite(id,n),S=ids.map(load);
  const R=Math.max(...S.flatMap(s=>[-s.meta.offset[0],s.width+s.meta.offset[0]]))+4,U=Math.max(...S.map(s=>-s.meta.offset[1]))+6,D=Math.max(...S.map(s=>s.height+s.meta.offset[1]))+6,W=2*R,H=U+D,K=Math.max(3,Math.min(8,Math.floor(1900/(W*4))));
  const nat=S.map(s=>{const b=Buffer.alloc(W*H*4);for(let y=0;y<s.height;y++)for(let x=0;x<s.width;x++){const i=(y*s.width+x)*4;if(s.rgba[i+3]>=250)s.rgba.copy(b,((y+s.meta.offset[1]+U)*W+x+s.meta.offset[0]+R)*4,i,i+4);}return b;});
  const sheet=(name,rows)=>{const T=Math.max(...rows.map(r=>r.length))*W*K,rgba=Buffer.alloc(T*rows.length*H*K*4,255);
    rows.forEach((r,j)=>r.forEach((im,c)=>{for(let y=0;y<H*K;y++)for(let x=0;x<W*K;x++){const q=((y/K|0)*W+(x/K|0))*4,o=((j*H*K+y)*T+c*W*K+x)*4;if(im[q+3])im.copy(rgba,o,q,q+4);
      else if(x===0||y===0)rgba.set([170,170,170,255],o);else if((x/K|0)===R&&(y/K|0)%4===0||(y/K|0)===U&&(x/K|0)%4===0)rgba.set([255,190,190,255],o);}}));writeFileSync(path.join(dir,name),encodePNG({width:T,height:rows.length*H*K,rgba}));};
  if(cmd==='prep'){
    sheet('native.png',[nat.slice(0,4),nat.slice(4)]);
    console.log(JSON.stringify({name:row.name,sprites:ids,climate:engineKey(id).climate,scale:K,cell:[W,H],origin:[R,U],views:S.map((s,d)=>({d,offset:s.meta.offset,size:[s.width,s.height]})),
      note:`native.png: d=0..3 above, d=4..7 below; in a cell the vehicle's origin is pixel (${R},${U}) (pink dotted lines), 1 pixel = ${K}x. Screen = (2x-2z, x+z-y) after turning by (d-1)*45 degrees.`}));
  }else if(cmd==='fit'){
    const shape=JSON.parse(readFileSync(file)),points=[...sceneMeshes({parts:shape.parts.map(p=>({...p,free:true}))}).values()].flat(2);
    const box=(d,v)=>{const to=pose(d,v),q=points.map(p=>{const [x,y,z]=to(p);return [2*(x-z),x+z-2*C-y];}),m=(f,k)=>f(...q.map(p=>p[k]));return [m(Math.min,0),m(Math.min,1),m(Math.max,0),m(Math.max,1)];};
    shape.views={};
    for(let d=0;d<8;d++){
      const [ox,oy]=S[d].meta.offset,want=[ox,oy,ox+S[d].width,oy+S[d].height],v={scale:[1,1,1],shift:[0,0]},size=(b,k)=>b[k+2]-b[k];
      // Seen end-on the drawing fixes width and length, otherwise length and height.
      for(let i=0;i<60;i++){
        const b=box(d,v),w=size(want,0)/size(b,0),h=size(want,1)/size(b,1);
        if(d%4===0){v.scale[0]*=w;v.scale[2]*=h**1.2;}else{v.scale[2]*=w;v.scale[1]*=(size(want,1)/size(box(d,v),1))**1.2;}
        const c=box(d,v);v.shift[0]+=(want[0]+want[2]-c[0]-c[2])/2;v.shift[1]+=(want[1]+want[3]-c[1]-c[3])/2;
      }
      shape.views[d]={scale:v.scale.map(n=>+n.toFixed(3)),shift:v.shift.map(n=>+n.toFixed(2))};
    }
    writeFileSync(file,JSON.stringify(shape,null,1));console.log(JSON.stringify(shape.views));
  }else{
    const {traceMapObject}=await import('../sprite-trace-export.mjs'),{sceneMeshes:mesh}=await import('./scene.mjs');
    const shape=JSON.parse(readFileSync(file)),{model,atlas}=traceMapObject(vehicleRecipe(shape,ids),load,'atlas'),out=[],stat=[];
    // The finished model turned like each view, with that view's own scale, over the native picture's frame.
    for(let d=0;d<8;d++){
      const im=render(turned(model,d,shape.views?.[d]),atlas,{left:-R,top:-U,width:W,height:H},{sy:32}).rgba;let u=0,b=0,e=0;
      for(let o=0;o<im.length;o+=4){const a=nat[d][o+3]>0,c=im[o+3]>0;u+=a||c;b+=a&&c;e+=a&&c&&Math.abs(im[o]-nat[d][o])+Math.abs(im[o+1]-nat[d][o+1])+Math.abs(im[o+2]-nat[d][o+2])<60;}
      out.push(im);stat.push({d,outline:+(b/u).toFixed(3),colour:+(e/u).toFixed(3)});
    }
    const base=path.basename(file,'.json')+(loaded?'-loaded':'');
    sheet(base+'-views.png',[nat.slice(0,4),out.slice(0,4),nat.slice(4),out.slice(4)]);
    console.log(JSON.stringify({views:stat,mean_outline:+(stat.reduce((n,s)=>n+s.outline,0)/8).toFixed(3),triangles:model.parts.reduce((n,p)=>n+p.indices.length/3,0),sheet:base+'-views.png: rows native d0-3, model d0-3, native d4-7, model d4-7'}));
  }
}
