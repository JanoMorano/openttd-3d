// GPL-2.0-only. Shared flat-shaded WebGL renderer with one shadow map, used by the
// low-poly prototype and by the preview of the real in-game town geometry.
// ---------- minimal WebGL with one shadow map ----------
const VERT=`attribute vec3 position;attribute vec3 normal;attribute vec3 colour;attribute vec2 uv;
uniform mat4 viewProj,lightViewProj;varying vec3 vNormal,vColour;varying vec4 vLightPos;varying vec2 vUv;
void main(){vNormal=normal;vColour=colour;vUv=uv;vLightPos=lightViewProj*vec4(position,1.);gl_Position=viewProj*vec4(position,1.);}`;
const FRAG=`precision highp float;varying vec3 vNormal,vColour;varying vec4 vLightPos;varying vec2 vUv;
uniform sampler2D shadowMap,atlas;uniform bool textured;uniform vec3 lightDir,sky,bounce;
float unpack(vec4 v){return dot(v,vec4(1.,1./255.,1./65025.,1./16581375.));}
void main(){
  vec3 n=normalize(vNormal);float ndl=max(dot(n,lightDir),0.);
  vec3 lp=vLightPos.xyz/vLightPos.w*.5+.5;float lit=1.;
  if(lp.x>0.&&lp.x<1.&&lp.y>0.&&lp.y<1.&&lp.z<1.){
    float bias=.0016+.004*(1.-ndl),sum=0.;
    for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)
      sum+=unpack(texture2D(shadowMap,lp.xy+vec2(float(i),float(j))/1024.))+bias<lp.z?0.:1.;
    lit=sum/9.;
  }
  vec3 ambient=mix(bounce,sky,.5+.5*n.y);
  vec3 base=textured?texture2D(atlas,vUv).rgb:vColour;
  gl_FragColor=vec4(base*(ambient+vec3(1.,.97,.92)*ndl*.78*lit),1.);
}`;
const DEPTH_FRAG=`precision highp float;
void main(){vec4 v=fract(gl_FragCoord.z*vec4(1.,255.,65025.,16581375.));gl_FragColor=v-v.yzww*vec4(1./255.,1./255.,1./255.,0.);}`;

function compile(gl,vertexSource,fragmentSource){
  const make=(type,source)=>{const s=gl.createShader(type);gl.shaderSource(s,source);gl.compileShader(s);
    if(!gl.getShaderParameter(s,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(s));return s;};
  const program=gl.createProgram();
  gl.attachShader(program,make(gl.VERTEX_SHADER,vertexSource));gl.attachShader(program,make(gl.FRAGMENT_SHADER,fragmentSource));
  gl.linkProgram(program);
  if(!gl.getProgramParameter(program,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(program));
  return program;
}
const multiply=(a,b)=>{const o=new Float32Array(16);
  for(let r=0;r<4;r++)for(let c=0;c<4;c++)o[c*4+r]=a[r]*b[c*4]+a[4+r]*b[c*4+1]+a[8+r]*b[c*4+2]+a[12+r]*b[c*4+3];return o;};
function lookAt(eye,target,up){
  const f=[target[0]-eye[0],target[1]-eye[1],target[2]-eye[2]],fl=Math.hypot(...f);const z=f.map(v=>-v/fl);
  let x=[up[1]*z[2]-up[2]*z[1],up[2]*z[0]-up[0]*z[2],up[0]*z[1]-up[1]*z[0]];const xl=Math.hypot(...x)||1;x=x.map(v=>v/xl);
  const y=[z[1]*x[2]-z[2]*x[1],z[2]*x[0]-z[0]*x[2],z[0]*x[1]-z[1]*x[0]];
  return new Float32Array([x[0],y[0],z[0],0,x[1],y[1],z[1],0,x[2],y[2],z[2],0,
    -(x[0]*eye[0]+x[1]*eye[1]+x[2]*eye[2]),-(y[0]*eye[0]+y[1]*eye[1]+y[2]*eye[2]),-(z[0]*eye[0]+z[1]*eye[1]+z[2]*eye[2]),1]);
}
const ortho=(r,t,near,far)=>new Float32Array([1/r,0,0,0,0,1/t,0,0,0,0,-2/(far-near),0,0,0,-(far+near)/(far-near),1]);

export function scene(canvas){
  const gl=canvas.getContext('webgl',{antialias:true,alpha:false,preserveDrawingBuffer:true});
  if(!gl)throw Error('WebGL není dostupné');
  const main=compile(gl,VERT,FRAG),depth=compile(gl,VERT,DEPTH_FRAG);
  const size=1024,shadowTexture=gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D,shadowTexture);
  gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,size,size,0,gl.RGBA,gl.UNSIGNED_BYTE,null);
  for(const [k,v] of [[gl.TEXTURE_MIN_FILTER,gl.NEAREST],[gl.TEXTURE_MAG_FILTER,gl.NEAREST],[gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE]])gl.texParameteri(gl.TEXTURE_2D,k,v);
  const frame=gl.createFramebuffer(),depthBuffer=gl.createRenderbuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER,frame);
  gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,shadowTexture,0);
  gl.bindRenderbuffer(gl.RENDERBUFFER,depthBuffer);gl.renderbufferStorage(gl.RENDERBUFFER,gl.DEPTH_COMPONENT16,size,size);
  gl.framebufferRenderbuffer(gl.FRAMEBUFFER,gl.DEPTH_ATTACHMENT,gl.RENDERBUFFER,depthBuffer);
  gl.bindFramebuffer(gl.FRAMEBUFFER,null);
  const buffers={position:gl.createBuffer(),normal:gl.createBuffer(),colour:gl.createBuffer(),uv:gl.createBuffer()};
  let count=0,atlas=null;
  function upload(mesh){
    for(const name of ['position','normal','colour','uv']){
      gl.bindBuffer(gl.ARRAY_BUFFER,buffers[name]);
      gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(mesh[name]),gl.STATIC_DRAW);
    }
    count=mesh.position.length/3;
  }
  function bind(program){
    for(const [name,stride] of [['position',3],['normal',3],['colour',3],['uv',2]]){
      const location=gl.getAttribLocation(program,name);if(location<0)continue;
      gl.bindBuffer(gl.ARRAY_BUFFER,buffers[name]);gl.enableVertexAttribArray(location);
      gl.vertexAttribPointer(location,stride,gl.FLOAT,false,0,0);
    }
  }
  function texture(image){
    atlas=gl.createTexture();gl.bindTexture(gl.TEXTURE_2D,atlas);
    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL,false);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,image);
    for(const [k,v] of [[gl.TEXTURE_MIN_FILTER,gl.NEAREST],[gl.TEXTURE_MAG_FILTER,gl.NEAREST],[gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE],[gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE]])gl.texParameteri(gl.TEXTURE_2D,k,v);
  }
  function draw(options){
    const {centre,radius,background,textured=false}=options;
    const direction=[-.46,.80,-.38],length=Math.hypot(...direction),light=direction.map(v=>v/length);
    const lightEye=[centre[0]+light[0]*3,centre[1]+light[1]*3,centre[2]+light[2]*3];
    const lightViewProj=multiply(ortho(radius*1.7,radius*1.7,.1,7),lookAt(lightEye,centre,[0,1,0]));
    gl.bindFramebuffer(gl.FRAMEBUFFER,frame);gl.viewport(0,0,size,size);
    gl.clearColor(1,1,1,1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
    gl.enable(gl.DEPTH_TEST);gl.useProgram(depth);bind(depth);
    gl.uniformMatrix4fv(gl.getUniformLocation(depth,'viewProj'),false,lightViewProj);
    gl.uniformMatrix4fv(gl.getUniformLocation(depth,'lightViewProj'),false,lightViewProj);
    gl.drawArrays(gl.TRIANGLES,0,count);
    gl.bindFramebuffer(gl.FRAMEBUFFER,null);
    gl.viewport(0,0,canvas.width,canvas.height);
    gl.clearColor(background[0],background[1],background[2],1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
    const yaw=Math.PI/4,pitch=Math.atan(Math.SQRT1_2);
    const eye=[centre[0]+Math.cos(pitch)*Math.sin(yaw)*4,centre[1]+Math.sin(pitch)*4,centre[2]+Math.cos(pitch)*Math.cos(yaw)*4];
    const aspect=canvas.width/canvas.height;
    const viewProj=multiply(ortho(radius*aspect,radius,.1,9),lookAt(eye,centre,[0,1,0]));
    gl.useProgram(main);bind(main);
    gl.uniformMatrix4fv(gl.getUniformLocation(main,'viewProj'),false,viewProj);
    gl.uniformMatrix4fv(gl.getUniformLocation(main,'lightViewProj'),false,lightViewProj);
    gl.uniform3fv(gl.getUniformLocation(main,'lightDir'),new Float32Array(light));
    gl.uniform3fv(gl.getUniformLocation(main,'sky'),new Float32Array([.54,.58,.63]));
    gl.uniform3fv(gl.getUniformLocation(main,'bounce'),new Float32Array([.36,.35,.31]));
    gl.uniform1i(gl.getUniformLocation(main,'textured'),textured?1:0);
    gl.activeTexture(gl.TEXTURE0);gl.bindTexture(gl.TEXTURE_2D,shadowTexture);
    gl.uniform1i(gl.getUniformLocation(main,'shadowMap'),0);
    gl.activeTexture(gl.TEXTURE1);gl.bindTexture(gl.TEXTURE_2D,atlas||shadowTexture);
    gl.uniform1i(gl.getUniformLocation(main,'atlas'),1);
    gl.drawArrays(gl.TRIANGLES,0,count);
  }
  return {upload,draw,texture};
}
