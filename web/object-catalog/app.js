const $ = selector => document.querySelector(selector);
const categories = ['Města', 'Továrny', 'Pozemní komunikace', 'Vlaky', 'Auta', 'Lodě', 'Letadla', 'Stromy', 'Objekty na mapě'];
categories.forEach((name, i) => {
  const button = document.createElement('button'); button.textContent = name;
  const count = document.createElement('small'); count.textContent = i === 0 ? '1' : '—'; button.append(count);
  if (i === 0) button.setAttribute('aria-current', 'page');
  button.onclick = () => {
    document.querySelectorAll('nav button').forEach(b => b.removeAttribute('aria-current'));
    button.setAttribute('aria-current', 'page');
    $('#object').hidden = i !== 0;
    $('#status').textContent = i === 0 ? '' : `${name}: objekty ještě nejsou vyexportované. Nyní posuzujeme budovu ID 0.`;
  };
  $('nav').append(button);
});
const dialog = $('dialog');
$('.close').onclick = () => dialog.close();
function enlarge(element) {
  const copy = element.cloneNode(true);
  if (element instanceof HTMLCanvasElement) copy.getContext('2d').drawImage(element, 0, 0);
  $('#enlarged').replaceChildren(copy); dialog.showModal();
}

// One shared WebGL2 context. The four visible canvases only retain the rendered pixels.
const surface = document.createElement('canvas'); surface.width = 480; surface.height = 360;
const gl = surface.getContext('webgl2', { antialias: true, preserveDrawingBuffer: true });
function renderer() {
  if (!gl) throw new Error('WebGL 2 není dostupné. Originály zůstávají k dispozici.');
  const shader = (type, source) => {
    const s = gl.createShader(type); gl.shaderSource(s, source); gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s;
  };
  const program = gl.createProgram();
  gl.attachShader(program, shader(gl.VERTEX_SHADER, `#version 300 es
    in vec3 position; in vec3 normal; in vec4 colour;
    uniform vec3 right; uniform vec3 up; uniform vec3 depth; uniform vec3 centre; uniform vec3 size;
    out vec3 tint;
    void main(){vec3 p=position-centre;gl_Position=vec4(dot(p,right)/size.x,dot(p,up)/size.y,-dot(p,depth)/size.z,1.0);
      float light=.55+.45*max(0.,dot(normal,normalize(vec3(-.5,1.,.7))));tint=colour.rgb*light;}`));
  gl.attachShader(program, shader(gl.FRAGMENT_SHADER, `#version 300 es
    precision highp float;in vec3 tint;out vec4 pixel;
    void main(){pixel=vec4(mix(12.92*tint,1.055*pow(tint,vec3(1./2.4))-.055,step(vec3(.0031308),tint)),1.);}`));
  gl.linkProgram(program); if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
  const uniform = (name, vector) => gl.uniform3fv(gl.getUniformLocation(program, name), vector);
  return (model, yaw, canvas) => {
    const positions = [], normals = [], colours = [], indices = [];
    for (const part of model.parts) {
      const offset = positions.length / 3; positions.push(...part.positions.flat()); normals.push(...part.normals.flat());
      colours.push(...part.colours.flat()); indices.push(...part.indices.map(i => i + offset));
    }
    if (!positions.length) throw new Error('Export neobsahuje geometrii.');
    const a = yaw * Math.PI / 180 + Math.PI / 4, e = .55;
    const right = [Math.cos(a), 0, -Math.sin(a)], up = [-Math.sin(a)*Math.sin(e), Math.cos(e), -Math.cos(a)*Math.sin(e)], depth = [Math.sin(a)*Math.cos(e), Math.sin(e), Math.cos(a)*Math.cos(e)];
    const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
    for (let i=0;i<positions.length;i+=3) for(let k=0;k<3;k++){min[k]=Math.min(min[k],positions[i+k]);max[k]=Math.max(max[k],positions[i+k]);}
    const centre = min.map((v,k)=>(v+max[k])/2), extent = Math.hypot(...max.map((v,k)=>v-min[k]))*.62;
    gl.useProgram(program); gl.viewport(0,0,surface.width,surface.height); gl.clearColor(.94,.95,.92,1); gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST);
    uniform('centre',centre);uniform('right',right);uniform('up',up);uniform('depth',depth);uniform('size',[extent*4/3,extent,extent*3]);
    const buffers=[];
    for(const [name, values, size] of [['position',positions,3],['normal',normals,3],['colour',colours,4]]){
      const buffer=gl.createBuffer();buffers.push(buffer);gl.bindBuffer(gl.ARRAY_BUFFER,buffer);gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(values),gl.STATIC_DRAW);
      const location=gl.getAttribLocation(program,name);gl.enableVertexAttribArray(location);gl.vertexAttribPointer(location,size,gl.FLOAT,false,0,0);
    }
    const index=gl.createBuffer();buffers.push(index);gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,index);gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,new Uint32Array(indices),gl.STATIC_DRAW);
    gl.drawElements(gl.TRIANGLES,indices.length,gl.UNSIGNED_INT,0);canvas.getContext('2d').drawImage(surface,0,0);buffers.forEach(b=>gl.deleteBuffer(b));
  };
}
async function json(file) { const response = await fetch(`/data/${file}`); if (!response.ok) throw new Error(`Chybí export ${file} (${response.status}).`); return response.json(); }
try {
  const sprites = await json('sprites.json');
  for (const sprite of sprites) {
    const button=document.createElement('button');button.className='sprite-button';button.setAttribute('aria-label',`Zvětšit originální sprite ${sprite.id}`);
    const box=document.createElement('div');box.className='sprite-box';const image=document.createElement('img');image.src=`/data/${sprite.file}`;image.alt=`OpenGFX sprite ${sprite.id}`;image.style.width=`${sprite.width*2}px`;
    image.onerror=()=>{$('#status').textContent=`Chyba načtení sprite ${sprite.id}.`;};box.append(image);const label=document.createElement('span');label.textContent=`#${sprite.id} · ${sprite.width} × ${sprite.height}`;button.append(box,label);button.onclick=()=>enlarge(image);$('#sprites').append(button);
  }
  $('#object').hidden=false;
  const provenance=await json('provenance.json');$('#provenance').textContent=`OpenGFX ${provenance.version} · ogfx1_base.grf SHA256 ${provenance.base_sha256}. ${provenance.scope}`;
  const draw=renderer(); const models=await json('models.json');const cache=new Map();
  async function show() {
    const key=`house-0-variant-${$('#variant').value}`;
    if(!cache.has(key)) cache.set(key,await json(models[key]));
    $('#views').replaceChildren();
    for(const yaw of [0,90,180,270]){
      const button=document.createElement('button');button.className='view-button';button.setAttribute('aria-label',`Zvětšit 3D pohled ${yaw} stupňů`);
      const canvas=document.createElement('canvas');canvas.width=480;canvas.height=360;draw(cache.get(key),yaw,canvas);
      const label=document.createElement('span');label.textContent=`${yaw}°`;button.append(canvas,label);button.onclick=()=>enlarge(canvas);$('#views').append(button);
    }
    $('#status').textContent='';
  }
  $('#variant').onchange=()=>show().catch(error=>{$('#status').textContent=error.message;});await show();
} catch(error) { $('#status').textContent=`Náhled není připraven: ${error.message}`; }
