// GPL-2.0-only. Manually authored OpenGFX 8.0 catalog study, not sprite reconstruction.
export const HOUSE1_PHASES=[
  {name:'Základy',reference:1426,description:'Základová deska, obvodové zdivo a patky obou spojených hmot.'},
  {name:'Spodní patra',reference:1427,description:'Část světlého nosného skeletu a nižšího cihlového křídla.',referenceNote:'Navržený mezikrok; nemá vlastní nativní sprite.'},
  {name:'Plná výška skeletu',reference:1427,description:'Otevřený vysoký skelet, nižší křídlo již vyzděné, bez hotových střech.'},
  {name:'Dokončování',reference:1428,description:'Spodní fasáda dokončená, horní dvě podlaží skeletu ještě otevřená; nižší střecha hotová.',referenceNote:'Navržený mezikrok, nikoli nový herní stav.'},
  {name:'Hotová budova',reference:1428,description:'Světlý osmipodlažní blok a nižší červené křídlo, zapuštěná okna, římsy a stupňovitě zjednodušené šikmé střechy.'},
];

export function buildHouse1Stages(materials){
  const lo=.0625,hi=.9375,join=.5,floor=.15,base=.025;
  return HOUSE1_PHASES.map((phase,stage)=>{
    const mesh={positions:[],normals:[],colours:[],uv0:[],indices:[],source_pixels:[]},modules=[],facades=[];
    function box(x0,y0,z0,x1,y1,z1,material,kind){
      const p=[[x0,y0,z0],[x1,y0,z0],[x1,y1,z0],[x0,y1,z0],[x0,y0,z1],[x1,y0,z1],[x1,y1,z1],[x0,y1,z1]];
      const faces=[[1,2,6,5],[4,7,3,0],[7,6,2,3],[0,1,5,4],[5,6,7,4],[0,3,2,1]],normals=[[1,0,0],[-1,0,0],[0,1,0],[0,-1,0],[0,0,1],[0,0,-1]];
      const {source_sprite:id,source_rect:[x,y,w,h]}=materials[material];
      for(let f=0;f<6;f++){const offset=mesh.positions.length;for(const [c,v] of faces[f].entries()){
        mesh.positions.push(p[v]);mesh.normals.push(normals[f]);mesh.colours.push([1,1,1,1]);mesh.uv0.push([0,0]);mesh.source_pixels.push([id,x+([1,2].includes(c)?w-1:0),y+([0,1].includes(c)?h-1:0)]);
      }for(const i of [0,1,2,0,2,3])mesh.indices.push(offset+i);}
      modules.push({kind,bounds:[[x0,y0,z0],[x1,y1,z1]],material});
    }
    const brick=stage<=2?'construction-brick':'brick',glass=stage<=2?'construction-glass':'glass',slab=stage<=2?'slab':'slab-finished';
    box(lo,0,lo,hi,base,hi,stage===0?'foundation':slab,'foundation');
    function block(x0,x1,count,family){
      const floors=stage===0?0:stage===1?count/2:count,top=base+floors*floor;
      // Main bay positions are structural authoring, not an inference algorithm.
      const bays=[3,6,3,6];
      function wall(side,a,b,y0,y1,inset,depth,paint,kind){
        if(family==='tower'&&side===1){y0=Math.max(y0,base+(stage===0?0:stage===1?2:4)*floor);if(y1<=y0)return;}
        if(side===0)box(x0+a*(x1-x0),y0,hi-inset-depth,x0+b*(x1-x0),y1,hi-inset,paint,kind);
        if(side===1)box(x1-inset-depth,y0,hi-b*(hi-lo),x1-inset,y1,hi-a*(hi-lo),paint,kind);
        if(side===2)box(x1-b*(x1-x0),y0,lo+inset,x1-a*(x1-x0),y1,lo+inset+depth,paint,kind);
        if(side===3)box(x0+inset,y0,lo+a*(hi-lo),x0+inset+depth,y1,lo+b*(hi-lo),paint,kind);
        facades.push({box:modules.length-1,side:side+1,group:family});
      }
      for(let side=0;side<4;side++){
        // Joined volumes have an internal seam, not two overlapping facades.
        if(family==='wing'&&side===3)continue;
        if(!floors){wall(side,0,1,base,base+.07,0,.035,'foundation',family+'-foundation');continue;}
        const paint=family==='tower'?(stage<4?'frame':'cream'):brick;
        for(let bay=0;bay<=bays[side];bay++){const u=bay/bays[side];wall(side,Math.max(0,u-.045),Math.min(1,u+.045),base,top,0,.035,paint,family+'-column');}
        for(let level=0;level<=floors;level++){const y=base+level*floor;wall(side,0,1,Math.max(base,y-.037),Math.max(base+.001,y),0,.035,paint,family+'-band');}
        for(let level=0;level<floors;level++)for(let bay=0;bay<bays[side];bay++){
          const enclosed=family==='wing'?stage>=2:stage===4||(stage===3&&level<count-2);
          if(!enclosed)continue;
          wall(side,bay/bays[side]+.045,(bay+1)/bays[side]-.045,base+level*floor+.002,base+(level+1)*floor-.037,.031,.012,glass,family+'-glass');
        }
      }
      for(let level=1;level<floors;level++){const y=base+level*floor;box(x0+.035,y-.012,lo+.035,x1-.035,y,hi-.035,slab,family+'-slab');}
      if(stage===0){for(const z of [lo,lo+(hi-lo)/3,lo+2*(hi-lo)/3,hi-.03])box(x0,.025,z,x0+.03,.16,z+.03,'foundation-frame',family+'-footing');}
      if(stage>=3&&(family==='wing'||stage===4)){
        const trim=family==='tower'?'cream':'brick';
        box(x0-.012,top-.018,lo-.012,x1+.012,top+.018,hi+.012,trim,family+'-cornice');
        // Broad steps keep the voxel style while representing an actual roof volume.
        for(let step=0;step<4;step++){
          const inset=step*(x1-x0)*.105,endInset=family==='tower'?step*.025:0;
          box(x0-.009+inset,top+.018+step*.039,lo-.009+endInset,x1+.009-inset,top+.018+(step+1)*.039,hi+.009-endInset,'roof',family+'-roof');
        }
        if(family==='wing')for(const z of [lo+.19,lo+.59]){
          box(x1-.10,top+.018,z,x1+.008,top+.12,z+.09,'brick','wing-dormer');
          box(x1-.11,top+.12,z-.008,x1+.015,top+.14,z+.098,'roof','wing-dormer-cap');
        }
      }
    }
    block(lo,join,8,'tower');block(join,hi,4,'wing');
    return {parts:[mesh],stage,name:phase.name,modules,facades,style:'manually-authored-structural-modules',preview_bounds:[[0,-.012,0],[1,1.46,1]],preview_elevation:Math.PI/6,unlit:false,proposal:true};
  });
}
