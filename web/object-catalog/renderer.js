// One shared WebGL2 context. The four visible canvases only retain the rendered pixels.
let surface, gl;

export function previewSidePart(part, yaw, centre, geometryOnly=false) {
  const fixed=part.preview_side_fixed_vertices;
  if(!fixed||(yaw!==90&&yaw!==270))return part;
  const [start,end]=fixed,[cx,,cz]=centre;
  const move=i=>i<start||i>=end;
  const positions=part.positions.map(([x,y,z],i)=>move(i)?[z+(cx-cz),y,cx+cz-x]:part.positions[i]);
  // Keep the textured donor's light direction. Rotate normals for the geometry view.
  const normals=geometryOnly?part.normals.map(([x,y,z],i)=>move(i)?[z,y,-x]:part.normals[i]):part.normals;
  return {...part,positions,normals};
}

export function createRenderer() {
  if(!surface){
    surface=document.createElement('canvas');surface.width=480;surface.height=360;
    gl=surface.getContext('webgl2',{antialias:true,preserveDrawingBuffer:true});
  }
  if (!gl) throw new Error('WebGL 2 není dostupné. Originály zůstávají k dispozici.');
  const shader = (type, source) => {
    const s = gl.createShader(type); gl.shaderSource(s, source); gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s)); return s;
  };
  const program = gl.createProgram();
  gl.attachShader(program, shader(gl.VERTEX_SHADER, `#version 300 es
    in vec3 position; in vec3 normal; in vec4 colour; in vec2 texcoord; in vec2 texrepeat; in vec4 texrect;
    uniform vec3 right; uniform vec3 up; uniform vec3 depth; uniform vec3 centre; uniform vec3 size;
    uniform bool geometryOnly;
    out vec3 tint; out vec3 litTint; out vec2 uv; out vec2 repeatUV; out vec4 rectUV; out float light;
    void main(){vec3 p=position-centre;gl_Position=vec4(dot(p,right)/size.x,dot(p,up)/size.y,-dot(p,depth)/size.z,1.0);
      vec3 key=geometryOnly?up-.45*right+.8*depth:vec3(-.5,1.,.7);
      light=.55+.45*max(0.,dot(normal,normalize(key)));tint=colour.rgb;litTint=colour.rgb*light;uv=texcoord;repeatUV=texrepeat;rectUV=texrect;}`));
  gl.attachShader(program, shader(gl.FRAGMENT_SHADER, `#version 300 es
    precision highp float;in vec3 tint;in vec3 litTint;in vec2 uv;in vec2 repeatUV;in vec4 rectUV;in float light;out vec4 pixel;
    uniform sampler2D atlas;uniform bool textured;uniform bool unlit;uniform bool geometryOnly;uniform float shadowOpacity;
    void main(){vec2 sampleUV=rectUV.z>0.?rectUV.xy+fract(repeatUV)*rectUV.zw:uv;vec4 texel=textured?texture(atlas,sampleUV):vec4(1.);if(texel.a<.5)discard;
      if(shadowOpacity>0.){pixel=vec4(0.,0.,0.,shadowOpacity);return;}
      vec3 c=geometryOnly?vec3(.72*light):textured?tint*texel.rgb*(unlit?1.:light):(unlit?tint:litTint);
      pixel=vec4(mix(12.92*c,1.055*pow(c,vec3(1./2.4))-.055,step(vec3(.0031308),c)),1.);}`));
  gl.linkProgram(program); if (!gl.getProgramParameter(program, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(program));
  const uniform = (name, vector) => gl.uniform3fv(gl.getUniformLocation(program, name), vector);
  const texture=gl.createTexture();let uploaded;
  gl.activeTexture(gl.TEXTURE0);gl.bindTexture(gl.TEXTURE_2D,texture);
  gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA8,1,1,0,gl.RGBA,gl.UNSIGNED_BYTE,new Uint8Array([255,255,255,255]));
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
  return (model, yaw, canvas, {geometryOnly=false}={}) => {
    const positions = [], normals = [], colours = [], indices = [],uvs=[],repeats=[],rects=[];
    const pivot=model.preview_bounds?.[0].map((min,k)=>(min+model.preview_bounds[1][k])/2);
    for (const original of model.parts) {
      const part=pivot?previewSidePart(original,yaw,pivot,geometryOnly):original;
      const offset = positions.length / 3; for (let i=0;i<part.positions.length;i++) {
        const p=part.positions[i], n=part.normals[i], m=part.instance || [1,0,0,0,0,1,0,0,0,0,1,0];
        for(let r=0;r<3;r++) positions.push(p[0]*m[r*4]+p[1]*m[r*4+1]+p[2]*m[r*4+2]+m[r*4+3]);
        const v=[0,1,2].map(r=>n[0]*m[r*4]+n[1]*m[r*4+1]+n[2]*m[r*4+2]);const length=Math.hypot(...v)||1;normals.push(...v.map(x=>x/length));
      }
      for(const c of part.colours) for(let k=0;k<4;k++) colours.push(c[k]*(part.tint?.[k]??1)); for(const i of part.indices) indices.push(i+offset);
      for(let i=0;i<part.positions.length;i++){uvs.push(...(part.uv0?.[i]||[0,0]));repeats.push(...(part.uv_repeat0?.[i]||[0,0]));rects.push(...(part.uv_rect?.[i]||[0,0,0,0]));}
    }
    if (!positions.length) throw new Error('Export neobsahuje geometrii.');
    const a = yaw * Math.PI / 180 + Math.PI / 4, e = model.preview_elevation??.55;
    const right = [Math.cos(a), 0, -Math.sin(a)], up = [-Math.sin(a)*Math.sin(e), Math.cos(e), -Math.cos(a)*Math.sin(e)], depth = [Math.sin(a)*Math.cos(e), Math.sin(e), Math.cos(a)*Math.cos(e)];
    const min = [Infinity, Infinity, Infinity], max = [-Infinity, -Infinity, -Infinity];
    for (let i=0;i<positions.length;i+=3) for(let k=0;k<3;k++){min[k]=Math.min(min[k],positions[i+k]);max[k]=Math.max(max[k],positions[i+k]);}
    // A construction study keeps the final building's framing across all phases.
    if(model.preview_bounds)for(let k=0;k<3;k++){min[k]=model.preview_bounds[0][k];max[k]=model.preview_bounds[1][k];}
    const centre = min.map((v,k)=>(v+max[k])/2), extent = Math.hypot(...max.map((v,k)=>v-min[k]))*.62;
    gl.useProgram(program); gl.viewport(0,0,surface.width,surface.height); gl.clearColor(.94,.95,.92,1); gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT); gl.enable(gl.DEPTH_TEST);
    gl.activeTexture(gl.TEXTURE0);gl.bindTexture(gl.TEXTURE_2D,texture);
    const textured=!geometryOnly&&Boolean(model.texture);
    const shadowOpacity=textured?(model.shadow_opacity??0):0;
    if(shadowOpacity){gl.enable(gl.BLEND);gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ZERO,gl.ONE);}
    else gl.disable(gl.BLEND);
    gl.uniform1f(gl.getUniformLocation(program,'shadowOpacity'),shadowOpacity);
    if(textured&&uploaded!==model.texture){
      gl.texImage2D(gl.TEXTURE_2D,0,gl.SRGB8_ALPHA8,gl.RGBA,gl.UNSIGNED_BYTE,model.texture);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.NEAREST);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MAG_FILTER,gl.NEAREST);
      gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);uploaded=model.texture;
    }
    gl.uniform1i(gl.getUniformLocation(program,'atlas'),0);gl.uniform1i(gl.getUniformLocation(program,'textured'),textured);gl.uniform1i(gl.getUniformLocation(program,'unlit'),Boolean(model.unlit));
    gl.uniform1i(gl.getUniformLocation(program,'geometryOnly'),geometryOnly);
    uniform('centre',centre);uniform('right',right);uniform('up',up);uniform('depth',depth);uniform('size',[extent*4/3,extent,extent*3]);
    const buffers=[];
    for(const [name, values, size] of [['position',positions,3],['normal',normals,3],['colour',colours,4],['texcoord',uvs,2],['texrepeat',repeats,2],['texrect',rects,4]]){
      const buffer=gl.createBuffer();buffers.push(buffer);gl.bindBuffer(gl.ARRAY_BUFFER,buffer);gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(values),gl.STATIC_DRAW);
      const location=gl.getAttribLocation(program,name);gl.enableVertexAttribArray(location);gl.vertexAttribPointer(location,size,gl.FLOAT,false,0,0);
    }
    const index=gl.createBuffer();buffers.push(index);gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER,index);gl.bufferData(gl.ELEMENT_ARRAY_BUFFER,new Uint32Array(indices),gl.STATIC_DRAW);
    gl.drawElements(gl.TRIANGLES,indices.length,gl.UNSIGNED_INT,0);canvas.getContext('2d').drawImage(surface,0,0);buffers.forEach(b=>gl.deleteBuffer(b));
  };
}
