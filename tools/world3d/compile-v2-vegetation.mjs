#!/usr/bin/env node
// OpenTTD-3D, GNU GPL version2. W37-007 authored volumetric vegetation compiler.
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { fileURLToPath } from "node:url";
const requireValue = value => { if (!value) throw new Error("invalid M1 vegetation recipe"); };
const number = (v,min,max) => Number.isFinite(v) && v >= min && v <= max;
const vector = value => Array.isArray(value) && value.length === 3 && value.every(v=>number(v,0,1));
const families = ["broadleaf","conifer","palm","cactus","toyland"];
const point = value => Array.isArray(value) && value.length === 3 && value.every(v => number(v,-64,64));
const triple = (value,min,max) => Array.isArray(value) && value.length === 3 && value.every(v => Number.isInteger(v) && number(v,min,max));

/* Flat-shaded geometry for current boxes and older faceted recipes. Each triangle
   carries the outward normal computed from its winding. */
const subtract = (a,b) => [a[0]-b[0],a[1]-b[1],a[2]-b[2]];
const cross = (a,b) => [a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
const length = a => Math.hypot(a[0],a[1],a[2]);
const unit = a => {const l=length(a); requireValue(l>1e-9); return [a[0]/l,a[1]/l,a[2]/l];};
const round = value => Math.round(value*1048576)/1048576;

class Solid {
	constructor(){this.triangles=[];}
	face(points,material){
		for(let i=2;i<points.length;++i){
			const a=points[0],b=points[i-1],c=points[i];
			const n=cross(subtract(b,a),subtract(c,a));
			if(length(n)<1e-7)continue; // A degenerate sliver carries no surface and no normal.
			this.triangles.push({a,b,c,n:unit(n),material});
		}
	}
}

function box(solid, min, max, material, openEnds) {
	const [x0,y0,z0] = min, [x1,y1,z1] = max;
	const a = [x0,y0,z0], b = [x1,y0,z0], c = [x1,y0,z1], d = [x0,y0,z1];
	const e = [x0,y1,z0], f = [x1,y1,z0], g = [x1,y1,z1], h = [x0,y1,z1];
	for (const side of [[a,e,f,b],[b,f,g,c],[c,g,h,d],[d,h,e,a]]) solid.face(side, material);
	if (!openEnds) {
		solid.face([a,b,c,d], material);
		solid.face([e,h,g,f], material);
	}
}

/** Prism, tapered prism or cone between two points; r1 of zero closes the solid in an apex. */
function tube(solid,from,to,r0,r1,sides,material){
	const axis=unit(subtract(to,from));
	const helper=Math.abs(axis[1])>.9?[1,0,0]:[0,1,0];
	const u=unit(cross(axis,helper)),v=cross(axis,u);
	const ring=(centre,radius)=>Array.from({length:sides},(_,i)=>{
		const angle=2*Math.PI*i/sides,c=Math.cos(angle)*radius,s=Math.sin(angle)*radius;
		return [centre[0]+u[0]*c+v[0]*s,centre[1]+u[1]*c+v[1]*s,centre[2]+u[2]*c+v[2]*s];
	});
	const low=ring(from,r0);
	if(r1<=0){
		for(let i=0;i<sides;++i)solid.face([low[i],low[(i+1)%sides],to],material);
	}else{
		const high=ring(to,r1);
		for(let i=0;i<sides;++i)solid.face([low[i],low[(i+1)%sides],high[(i+1)%sides],high[i]],material);
		solid.face(high,material); // top cap: the ring is wound outward about +axis
	}
	solid.face([...low].reverse(),material); // bottom cap faces -axis
}

const ICOSAHEDRON=(()=>{
	const t=(1+Math.sqrt(5))/2;
	const points=[[-1,t,0],[1,t,0],[-1,-t,0],[1,-t,0],[0,-1,t],[0,1,t],[0,-1,-t],[0,1,-t],[t,0,-1],[t,0,1],[-t,0,-1],[-t,0,1]].map(unit);
	const faces=[[0,11,5],[0,5,1],[0,1,7],[0,7,10],[0,10,11],[1,5,9],[5,11,4],[11,10,2],[10,7,6],[7,1,8],
		[3,9,4],[3,4,2],[3,2,6],[3,6,8],[3,8,9],[4,9,5],[2,4,11],[6,2,10],[8,6,7],[9,8,1]];
	return {points,faces};
})();

/** Faceted crown: the icosahedron, optionally subdivided once, scaled and placed. */
function icosphere(solid,centre,radius,detail,scale,material){
	let faces=ICOSAHEDRON.faces.map(f=>f.map(i=>ICOSAHEDRON.points[i]));
	for(let step=0;step<detail;++step){
		const next=[];
		for(const [a,b,c] of faces){
			const ab=unit([a[0]+b[0],a[1]+b[1],a[2]+b[2]]),bc=unit([b[0]+c[0],b[1]+c[1],b[2]+c[2]]),ca=unit([c[0]+a[0],c[1]+a[1],c[2]+a[2]]);
			next.push([a,ab,ca],[ab,b,bc],[ca,bc,c],[ab,bc,ca]);
		}
		faces=next;
	}
	const place=p=>[centre[0]+p[0]*radius*scale[0],centre[1]+p[1]*radius*scale[1],centre[2]+p[2]*radius*scale[2]];
	for(const face of faces)solid.face(face.map(place),material);
}

function BuildSolid(parts,lod,palette){
	const solid=new Solid();
	for(const part of parts){
		const material=palette.indexOf(part.material); requireValue(material>=0);
		if(part.kind==="box")box(solid,part.min,part.max,material,part.open_ends);
		else if(part.kind==="tube")tube(solid,part.from,part.to,part.r0,part.r1,part.sides[lod],material);
		else if(part.kind==="icosphere")icosphere(solid,part.centre,part.radius,part.detail[lod],part.scale||[1,1,1],material);
		else requireValue(false);
	}
	requireValue(solid.triangles.length>=12);
	const vertices=[],indices=[];
	let bounds=null;
	for(const triangle of solid.triangles)for(const key of ["a","b","c"]){
		const p=triangle[key].map(round),n=triangle.n;
		bounds=bounds?{min:bounds.min.map((v,i)=>Math.min(v,p[i])),max:bounds.max.map((v,i)=>Math.max(v,p[i]))}
			:{min:[...p],max:[...p]};
		indices.push(vertices.length);vertices.push([...p,...n,triangle.material]);
	}
	return {vertices,indices,bounds};
}

export function CompileVegetation(source) {
	requireValue(source && Object.keys(source).sort().join() === ["schema_version","kind","voxel_size","lod_steps","palette","families","growth_scales","growth_tints","types"].sort().join());
	requireValue(source.schema_version === 1 && source.kind === "m1-lowpoly-vegetation" && source.voxel_size === .0625 && JSON.stringify(source.lod_steps) === "[3,6,10]");
	requireValue(Array.isArray(source.types) && source.types.length === 41);
	for (let i=0;i<41;++i) {
		const row=source.types[i], climate=i<12?0:i<20?1:i<32?2:3;
		requireValue(Array.isArray(row) && row.length===6 && row[0]===i && row[1]===climate && Number.isInteger(row[2]) && number(row[2],0,4) &&
			number(row[3],.5,1.5) && number(row[4],0,359) && vector(row[5]) && (i!==27 || row[2]===3));
	}
	requireValue(Array.isArray(source.growth_scales) && source.growth_scales.length===7 && source.growth_scales.every(v=>number(v,.1,1.5)));
	requireValue(Array.isArray(source.growth_tints) && source.growth_tints.length===7 && source.growth_tints.every(vector));
	requireValue(Array.isArray(source.families) && source.families.length===5 && source.families.every((f,i)=>f.id===families[i] && Object.keys(f).sort().join()==="alive,dead,id"));
	requireValue(Array.isArray(source.palette) && source.palette.length>=1 && source.palette.length<=64);
	for (const entry of source.palette) {
		requireValue(typeof entry?.id==="string" && Array.isArray(entry.rgba) && entry.rgba.length===4 &&
			entry.rgba.every(v=>Number.isInteger(v) && number(v,0,255)) && entry.rgba[3]===255);
	}
	const palette=source.palette.map(entry=>entry.id);
	requireValue(new Set(palette).size===palette.length);
	const authored=[];
	for (const family of source.families) for (const form of ["alive","dead"]) {
		const parts=family[form]; requireValue(Array.isArray(parts) && parts.length>=1 && parts.length<=16);
		for(const part of parts){
			requireValue(part && typeof part==="object" && typeof part.material==="string" && palette.includes(part.material));
			if(part.kind==="box")requireValue(["kind,material,max,min","kind,material,max,min,open_ends"].includes(Object.keys(part).sort().join()) &&
				point(part.min) && point(part.max) && part.min.every((v,i)=>v<part.max[i]) && (part.open_ends===undefined || part.open_ends===true));
			else if(part.kind==="tube")requireValue(Object.keys(part).sort().join()==="from,kind,material,r0,r1,sides,to" &&
				point(part.from) && point(part.to) && number(part.r0,0,32) && number(part.r1,0,32) && part.r0>0 && triple(part.sides,3,16));
			else if(part.kind==="icosphere")requireValue(["centre,detail,kind,material,radius","centre,detail,kind,material,radius,scale"].includes(Object.keys(part).sort().join()) &&
				point(part.centre) && number(part.radius,.1,32) && triple(part.detail,0,2) && (part.scale===undefined || (point(part.scale) && part.scale.every(v=>v>0))));
			else requireValue(false);
		}
		authored.push({id:`${family.id}_${form}`,parts});
	}
	const canonical=JSON.stringify({voxel_size:source.voxel_size,palette:source.palette,families:source.families});
	return [0,1,2].map(lod=>{
		const models=authored.map(model=>{
			const {vertices,indices,bounds}=BuildSolid(model.parts,lod,palette);
			// The root anchor is the planting point, so the solid stands on y zero and straddles the origin.
			requireValue(bounds.min[1]===0 && bounds.min[0]<=0 && bounds.max[0]>=0 && bounds.min[2]<=0 && bounds.max[2]>=0);
			const scaled=vertices.map(v=>[round(v[0]*source.voxel_size),round(v[1]*source.voxel_size),round(v[2]*source.voxel_size),v[3],v[4],v[5],v[6]]);
			const box={min:[0,1,2].map(a=>Math.min(...scaled.map(v=>v[a]))),max:[0,1,2].map(a=>Math.max(...scaled.map(v=>v[a])))};
			// voxel_count only bounds the vertex and index arrays in the reader; these solids carry no lattice.
			const cells=Math.max(Math.ceil(scaled.length/24),Math.ceil(indices.length/36),1);
			requireValue(cells<=16384 && scaled.length>=24 && indices.length>=36);
			return {id:model.id,voxel_count:cells,bounds:box,anchors:{root:[0,0,0]},vertices:scaled,indices};
		});
		return Buffer.from(JSON.stringify({schema_version:1,pack_id:"m1",canonical_source_sha256:crypto.createHash("sha256").update(canonical+`|lod${lod}`).digest("hex"),palette:source.palette,models})+"\n");
	});
}
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),"../..");
const hash=bytes=>crypto.createHash("sha256").update(bytes).digest("hex");
function file(relative) {
	requireValue(typeof relative==="string" && relative.startsWith("assets/world3d/v2/m1/") && relative.split("/").every(p=>/^[A-Za-z0-9_-][A-Za-z0-9_.-]*$/u.test(p) && p!==".."));
	let current=root;for(const part of relative.split("/")){current=path.join(current,part);requireValue(!fs.lstatSync(current).isSymbolicLink());}
	requireValue(fs.lstatSync(current).isFile());return fs.readFileSync(current);
}
function main() {
	const output=process.argv[2]; requireValue(typeof output==="string" && /^build\/v2\/[A-Za-z0-9_-]+(?:\/[A-Za-z0-9_-]+)*$/u.test(output));
	const sourcePath="assets/world3d/v2/m1/trees.vox.json", bytes=file(sourcePath), provenance=JSON.parse(file("assets/world3d/v2/m1/trees.provenance.json"));
	requireValue(provenance.license==="GPL-2.0-only" && provenance.source_path===sourcePath && provenance.source_sha256===hash(bytes) && Array.isArray(provenance.references) && provenance.references.length>=3);
	for(const ref of provenance.references)requireValue(hash(file(ref.path))===ref.sha256);
	let target=root;for(const part of output.split("/")){target=path.join(target,part);if(!fs.existsSync(target))fs.mkdirSync(target);requireValue(fs.lstatSync(target).isDirectory() && !fs.lstatSync(target).isSymbolicLink());}
	const packs=CompileVegetation(JSON.parse(bytes));const manifest={schema_version:1,recipe_sha256:hash(bytes),packs:[]};
	for(let lod=0;lod<3;++lod){const name=`trees-lod${lod}.pack.json`;fs.writeFileSync(path.join(target,name),packs[lod]);manifest.packs.push({file:name,sha256:hash(packs[lod]),canonical_source_sha256:JSON.parse(packs[lod]).canonical_source_sha256});}
	const source=JSON.parse(bytes), bindings={schema_version:1,kind:"m1-vegetation-bindings",source_sha256:hash(bytes),families:source.families.map(f=>f.id),growth_scales:source.growth_scales,growth_tints:source.growth_tints,types:source.types};
	const mapping=JSON.stringify(bindings)+"\n";fs.writeFileSync(path.join(target,"trees.mapping.json"),mapping);manifest.mapping_sha256=hash(mapping);
	fs.writeFileSync(path.join(target,"trees.manifest.json"),JSON.stringify(manifest,null,2)+"\n");
	console.log(JSON.stringify({result:"pass",models:30,lods:3,output}));
}
if (process.argv[1] && path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) main();
