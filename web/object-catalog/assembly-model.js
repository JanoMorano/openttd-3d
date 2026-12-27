// Catalog authoring only. All coordinates are world-space, Y up.
const EPS=1e-9,AXES=[0,1,2],FIELDS={positions:3,normals:3,uv0:2,colours:4,uv_repeat0:2,uv_rect:4};
const IDENTITY=[1,0,0,0,0,1,0,0,0,0,1,0];
const tangent=[[1,0,0],[0,0,-1],[-1,0,0],[0,0,1]],outward=[[0,0,1],[1,0,0],[0,0,-1],[-1,0,0]];
const dot=(a,b)=>a.reduce((s,v,k)=>s+v*b[k],0);
const sub=(a,b)=>a.map((v,k)=>v-b[k]);
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const unit=v=>{const l=Math.hypot(...v);return l?v.map(x=>x/l):[0,0,0];};
const centre=b=>b[0].map((v,k)=>(v+b[1][k])/2);
const extent=b=>sub(b[1],b[0]);
function index(value,count,name){if(!Number.isInteger(value)||value<0||value>=count)throw Error(`Invalid ${name} index: ${value}`);}

export function modelBounds(model){
  const low=[Infinity,Infinity,Infinity],high=[-Infinity,-Infinity,-Infinity];
  for(const part of model.parts)for(const p of part.positions){const m=part.instance||IDENTITY;
    for(const k of AXES){const v=dot(p,m.slice(k*4,k*4+3))+m[k*4+3];low[k]=Math.min(low[k],v);high[k]=Math.max(high[k],v);}
  }
  if(!low.every(Number.isFinite))throw Error('Source model has no geometry.');
  return [low,high];
}

export function cellBounds(bounds,cell){
  index(cell,8,'cell');const q=cell%4,positive=[q===1||q===2,cell>=4,q===0||q===1];
  return [0,1].map(end=>bounds[0].map((v,k)=>positive[k]?(end?bounds[1][k]:(v+bounds[1][k])/2):(end?(v+bounds[1][k])/2:v)));
}

export function panelBounds(bounds,panel,depth=.08){
  index(panel,16,'panel');if(!(depth>0&&depth<=.5))throw Error('Panel depth must be greater than 0 and at most .5.');
  const side=Math.floor(panel/4),half=panel%2,layer=Math.floor(panel%4/2),b=bounds.map(v=>[...v]);
  const axis=side%2===0?2:0,t=side%2===0?0:2,positive=side<2,forward=tangent[side][t]>0;
  const middle=(b[0][t]+b[1][t])/2,midY=(b[0][1]+b[1][1])/2;
  b[(half===1)===forward?0:1][t]=middle;b[layer?0:1][1]=midY;
  const thickness=(b[1][axis]-b[0][axis])*depth;
  b[positive?0:1][axis]=b[positive?1:0][axis]+(positive?-thickness:thickness);
  return b;
}

export function defaultRecipe(object,variant){
  return {slots:Array.from({length:8},(_,piece)=>({object,variant,piece,rotation:0,mirror:false})),panels:Array(16).fill(null),depth:.08};
}

function matrixInfo(m){
  const [a,b,c,,d,e,f,,g,h,i]=m;
  const cofactor=[e*i-f*h,f*g-d*i,d*h-e*g,c*h-b*i,a*i-c*g,b*g-a*h,b*f-c*e,c*d-a*f,a*e-b*d];
  const determinant=a*cofactor[0]+b*cofactor[1]+c*cofactor[2];
  if(Math.abs(determinant)<1e-15)throw Error('Unsupported singular geometry transform.');
  return {cofactor,determinant};
}

function transformPart(part,m,key=part.source_key){
  const {cofactor,determinant}=matrixInfo(m),out={...part,positions:[],normals:[],indices:[...part.indices]};
  delete out.instance;delete out.tint;
  if(key!==undefined)out.source_key=key;
  for(const field of Object.keys(FIELDS).filter(k=>k!=='positions'&&k!=='normals'))if(part[field])out[field]=part[field].map(v=>[...v]);
  for(let j=0;j<part.positions.length;j++){
    out.positions.push(AXES.map(k=>dot(part.positions[j],m.slice(k*4,k*4+3))+m[k*4+3]));
    const n=part.normals[j];out.normals.push(unit(AXES.map(k=>dot(n,cofactor.slice(k*3,k*3+3))/determinant)));
  }
  if(part.tint)out.colours=part.colours.map(c=>c.map((v,k)=>v*(part.tint[k]??1)));
  if(determinant<0)for(let i=0;i<out.indices.length;i+=3)[out.indices[i+1],out.indices[i+2]]=[out.indices[i+2],out.indices[i+1]];
  return out;
}
const flatten=(model,key)=>model.parts.map(part=>transformPart(part,part.instance||IDENTITY,key??part.source_key));
function emptyPart(part){
  const out={...part,indices:[]};for(const field of Object.keys(FIELDS))if(part[field])out[field]=[];return out;
}
function vertex(part,i){return Object.fromEntries(Object.keys(FIELDS).filter(k=>part[k]).map(k=>[k,part[k][i]]));}
function interpolate(a,b,t){return Object.fromEntries(Object.keys(a).map(k=>[k,a[k].map((v,i)=>v+(b[k][i]-v)*t)]));}
function plane(poly,axis,value,keepHigh){
  const result=[];
  for(let i=0;i<poly.length;i++){
    const a=poly[i],b=poly[(i+1)%poly.length],da=a.positions[axis]-value,db=b.positions[axis]-value;
    // Use the same signed plane for classification and intersection. An EPS
    // offset here can turn a near-parallel edge intersection into extrapolation.
    const insideA=keepHigh?da>=0:da<=0,insideB=keepHigh?db>=0:db<=0;
    if(insideA)result.push(a);
    if(insideA!==insideB){const v=interpolate(a,b,da/(da-db));v.positions[axis]=value;result.push(v);}
  }
  return result;
}
function appendPolygon(out,poly){
  for(let i=1;i+1<poly.length;i++){
    const triangle=[poly[0],poly[i],poly[i+1]];
    if(Math.hypot(...cross(sub(triangle[1].positions,triangle[0].positions),sub(triangle[2].positions,triangle[0].positions)))<EPS*EPS)continue;
    for(const v of triangle){out.indices.push(out.positions.length);for(const k of Object.keys(FIELDS))if(out[k])out[k].push(k==='normals'?unit(v[k]):[...v[k]]);}
  }
}
function clippedTriangle(vertices,bounds){
  let poly=vertices;
  for(const axis of AXES)for(const end of [0,1]){poly=plane(poly,axis,bounds[end][axis],end===0);if(!poly.length)return poly;}
  return poly;
}

// A batch qualifies only when its twelve triangles cover the six complete
// faces of an axis-aligned box. Vertex-count divisibility alone is not enough.
function boxBatch(part,indices){
  if(indices.length!==36)return null;
  const points=indices.map(i=>part.positions[i]),b=[0,1].map(end=>AXES.map(k=>Math[end?'max':'min'](...points.map(v=>v[k])))),size=extent(b);
  if(size.some(v=>v<=EPS))return null;
  if(points.some(p=>p.some((v,k)=>Math.abs(v-b[0][k])>EPS&&Math.abs(v-b[1][k])>EPS)))return null;
  const counts=Array(6).fill(0),areas=Array(6).fill(0),faces=[];
  for(let i=0;i<36;i+=3){const t=points.slice(i,i+3),n=cross(sub(t[1],t[0]),sub(t[2],t[0]));
    const face=Array.from({length:6},(_,f)=>f).find(f=>t.every(p=>Math.abs(p[Math.floor(f/2)]-b[f%2][Math.floor(f/2)])<EPS));
    if(face===undefined||dot(n,AXES.map(k=>k===Math.floor(face/2)?(face%2?1:-1):0))<=0)return null;
    counts[face]++;areas[face]+=Math.hypot(...n)/2;faces.push(face);
  }
  if(counts.some((n,f)=>n!==2||Math.abs(areas[f]-size[(Math.floor(f/2)+1)%3]*size[(Math.floor(f/2)+2)%3])>EPS))return null;
  return {bounds:b,faces};
}
function clipParts(parts,bounds){
  const result=[];let open=false,caps=false;
  for(const part of parts){const out=emptyPart(part);
    for(let start=0;start<part.indices.length;){
      const indices=part.indices.slice(start,start+36),box=boxBatch(part,indices);
      if(box){
        const intersection=[0,1].map(end=>AXES.map(k=>Math[end?'min':'max'](box.bounds[end][k],bounds[end][k])));
        if(extent(intersection).every(v=>v>EPS)){
          for(let i=0;i<36;i+=3){const face=box.faces[i/3],axis=Math.floor(face/2),end=face%2;
            const shift=intersection[end][axis]-box.bounds[end][axis];
            const vertices=indices.slice(i,i+3).map(j=>{const v=vertex(part,j);return {...v,positions:v.positions.map((x,k)=>x+(k===axis?shift:0))};});
            appendPolygon(out,clippedTriangle(vertices,intersection));if(Math.abs(shift)>EPS)caps=true;
          }
        }
        start+=36;
      }else{
        const vertices=part.indices.slice(start,start+3).map(j=>vertex(part,j)),poly=clippedTriangle(vertices,bounds);
        if(poly.length&&vertices.some(v=>v.positions.some((x,k)=>x<bounds[0][k]-EPS||x>bounds[1][k]+EPS)))open=true;
        appendPolygon(out,poly);start+=3;
      }
    }
    if(out.indices.length)result.push(out);
  }
  return {parts:result,cut_surface_status:open?'open-triangle-cuts':caps?'closed-box-reused-faces':'unchanged',generated_cut_faces:caps,
    cut_surface_limitations:open?['Arbitrary triangle cuts are uncapped; hidden interiors are not reconstructed.']:caps?['Box cut faces reuse existing parallel face UVs; they do not reconstruct hidden artwork.']:[]};
}

export function clipModel(model,bounds){
  return {...model,...clipParts(flatten(model,model.source_key),bounds),preview_bounds:bounds.map(v=>[...v])};
}

function fittingMatrix(source,destination,sourceFrame,destinationFrame,rotation,mirror){
  const sc=centre(source),dc=centre(destination),ss=extent(source),ds=extent(destination);
  const angle=rotation*Math.PI/180,c=Math.round(Math.cos(angle)),s=Math.round(Math.sin(angle)),reflection=mirror?-1:1;
  // A flat axis uses unit scale: it stays a plane at the destination centre
  // instead of inventing volume, while its normal transform stays invertible.
  return AXES.flatMap(k=>{
    const row=AXES.map(j=>(ds[k]>EPS?ds[k]:1)/(ss[j]>EPS?ss[j]:1)*(
      destinationFrame[0][k]*(c*reflection*sourceFrame[0][j]-s*sourceFrame[1][j])+
      destinationFrame[1][k]*(s*reflection*sourceFrame[0][j]+c*sourceFrame[1][j])+destinationFrame[2][k]*sourceFrame[2][j]));
    return [...row,dc[k]-dot(row,sc)];
  });
}
const cellFrame=[[1,0,0],[0,0,-1],[0,1,0]];
const panelFrame=panel=>{const side=Math.floor(panel/4);return [tangent[side],[0,1,0],outward[side]];};
function checkEntry(entry,count){
  index(entry.piece,count,count===8?'cell piece':'panel piece');
  if(![0,90,180,270].includes(entry.rotation??0))throw Error('Unsupported rotation; use 0,90,180,270 degrees.');
  if(typeof entry.object!=='string'||!(typeof entry.variant==='string'||Number.isInteger(entry.variant)&&entry.variant>=0))throw Error('Invalid source object/variant.');
}
function subtractRegion(parts,region,bounds){
  // Six disjoint slabs cover the complement of the skin region. Each slab
  // clips actual geometry; it never substitutes a filled destination box.
  const results=[],remaining=bounds.map(v=>[...v]);
  for(const axis of AXES)for(const end of [0,1]){
    const edge=region[end][axis];
    if(end===0?edge>remaining[0][axis]+EPS:edge<remaining[1][axis]-EPS){
      const slab=remaining.map(v=>[...v]);slab[1-end][axis]=edge;results.push(clipParts(parts,slab));remaining[end][axis]=edge;
    }
  }
  return results;
}
function surfaceMetadata(results){
  return {cut_surface_status:results.some(r=>r.cut_surface_status==='open-triangle-cuts')?'open-triangle-cuts':results.some(r=>r.generated_cut_faces)?'closed-box-reused-faces':'unchanged',
    generated_cut_faces:results.some(r=>r.generated_cut_faces),cut_surface_limitations:[...new Set(results.flatMap(r=>r.cut_surface_limitations))]};
}

export function composeAssembly(target,recipe,sources){
  if(recipe.slots?.length!==8||recipe.panels?.length!==16)throw Error('Assembly requires eight cells and sixteen panels.');
  const bounds=modelBounds(target),depth=recipe.depth??.08,cache=new Map(),results=[];
  for(const [entries,count] of [[recipe.slots,8],[recipe.panels,16]])for(const entry of entries)if(entry)checkEntry(entry,count);
  function source(entry){const key=entry.object+':'+entry.variant;
    if(!cache.has(key)){const model=sources.get(key);if(!model)throw Error(`Missing source model: ${key}`);cache.set(key,{bounds:modelBounds(model),parts:flatten(model,key)});}
    return cache.get(key);
  }
  // Validate even an identity recipe's source references before taking its
  // exact-surface fast path (no duplicated boundary faces or added caps).
  for(const entry of [...recipe.slots,...recipe.panels])if(entry)source(entry);
  const targetKey=target.source_key??[...sources].find(([,model])=>model===target)?.[0];
  const identity=recipe.slots.every((e,i)=>e&&e.object+':'+e.variant===targetKey&&e.piece===i&&!(e.rotation??0)&&!e.mirror);
  let parts;
  if(identity)parts=flatten(target,targetKey);
  else{parts=[];
    for(let i=0;i<8;i++){const e=recipe.slots[i];if(!e)continue;const model=source(e),from=cellBounds(model.bounds,e.piece),to=cellBounds(bounds,i),cut=clipParts(model.parts,from);
      results.push(cut);const matrix=fittingMatrix(from,to,cellFrame,cellFrame,e.rotation??0,e.mirror);parts.push(...cut.parts.map(p=>transformPart(p,matrix)));
    }
  }
  for(let i=0;i<16;i++){const e=recipe.panels[i];if(!e)continue;
    const model=source(e),from=panelBounds(model.bounds,e.piece,depth),to=panelBounds(bounds,i,depth);
    if(extent(from).some(v=>v<=EPS)||extent(to).some(v=>v<=EPS))throw Error('Unsupported panel override on zero-extent source or target.');
    const body=subtractRegion(parts,to,bounds),cut=clipParts(model.parts,from);results.push(...body,cut);
    const matrix=fittingMatrix(from,to,panelFrame(e.piece),panelFrame(i),e.rotation??0,e.mirror);
    parts=[...body.flatMap(r=>r.parts),...cut.parts.map(p=>transformPart(p,matrix))];
  }
  const out={...target,parts,preview_bounds:bounds.map(v=>[...v]),assembly_recipe:structuredClone(recipe),...surfaceMetadata(results)};
  delete out.texture;return out;
}
