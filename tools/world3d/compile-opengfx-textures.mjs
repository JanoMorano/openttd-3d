import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { createHash } from "node:crypto";
import { crc32, gunzipSync, inflateSync } from "node:zlib";

const ROOT = fileURLToPath(new URL("../../", import.meta.url));
const ARCHIVE = "8dec4a30629464edc81c974f19d00c3c5b1943877d732414758c904634f76f46";
const COMMIT = "e68bd9b7cb60305aa98c687b6836e0e0b08e2847";
const PREFIX = `OpenGFX-${COMMIT}/`;
const WINDOWS = "63fc4698a002de3fc9383d8998300bfc9d6e775acfbfe77a80d5d5d58ba41d19";
const DOS = "92c02d0a4e68560751fefb4acd939bf2641661e7c1e86f43a6e46b2e2d8094a9";
const NORMALIZATION = "6ebe583a469753a4d7583316f678102f50fdc7e28f88c8fba44e1d2ccf624625";
const NATIVE_TABLE = { path: "src/table/palette_convert.h", sha256: "e46d6a7ee49bae0be54aa6aaf7a56e63cb29d090781413e2c520763f08ae63ac" };
const NATIVE_PALETTE = { path: "src/table/palettes.h", sha256: "b88ae9883d336aa44b23afdee48636a2ddb03a2fa4326f141eb7fe0febabf247" };
const NOTICES = new Map([
	["README.md","c3021f3fb1c9c0f5de501772d5fe099d4c483651f60ab253b2cb291b367de3d2"],
	["LICENSE","8177f97513213526df2cf6184d8ff986c675afb514d4e68a404010521b880643"],
	["docs/authoroverview.csv","d912b345c5a772bc581b9999d8a68c4d2c8878c65e1028fb3ab3a66fdc1db924"],
]);
const sha256 = bytes => createHash("sha256").update(bytes).digest("hex");
function need(value, message) { if (!value) throw new Error(message); }
function integer(value, name) { need(Number.isSafeInteger(value) && Math.abs(value) <= 0x7fffffff, `invalid integer ${name}`); return value; }
function text(value, name) { need(typeof value === "string" && value.length > 0 && value.length <= 4096 && !/[\x00-\x1f]/.test(value), `invalid ${name}`); return value; }
function memberPath(value, directory = false) {
	text(value,"member path");
	if (directory && value.endsWith("/")) value = value.slice(0,-1);
	need(!value.startsWith("/") && !/[\\:]/.test(value) && value.split("/").every(part => part && part !== "." && part !== ".."), "unsafe member path");
	return value;
}
function keys(object, allowed, required = allowed) {
	need(object && typeof object === "object" && !Array.isArray(object), "object required");
	need(Object.keys(object).every(k => allowed.includes(k)) && required.every(k => Object.hasOwn(object,k)), "invalid or missing fields");
}
function equal(a,b) {
	if(a===b)return true;
	if(!a || !b || typeof a!=="object" || typeof b!=="object" || Array.isArray(a)!==Array.isArray(b))return false;
	const left=Object.keys(a),right=Object.keys(b);
	return left.length===right.length && left.every(k=>Object.hasOwn(b,k) && equal(a[k],b[k]));
}
function utf8(bytes) { return new TextDecoder("utf-8",{fatal:true}).decode(bytes); }

/** Validate gzip/ustar in memory. Returns owned regular-file bytes by archive name. */
export function ReadTextureSourceTar(gzipBytes) {
	need(gzipBytes instanceof Uint8Array && gzipBytes.length > 0 && gzipBytes.length <= 32*1024*1024, "invalid gzip size");
	const bytes = gunzipSync(gzipBytes,{maxOutputLength:128*1024*1024});
	const files = new Map(), names = new Set(); let offset = 0, count = 0, ended = false;
	const string = field => { const end=field.indexOf(0); if(end<0)return utf8(field); need(field.subarray(end).every(v=>v===0),"ambiguous tar string"); return utf8(field.subarray(0,end)); };
	const octal = field => { const s=field.toString("latin1").replace(/\0/g,"").trim(); need(/^[0-7]+$/.test(s),"invalid tar number"); const n=parseInt(s,8); need(Number.isSafeInteger(n),"tar number overflow"); return n; };
	while (offset < bytes.length) {
		need(offset+512 <= bytes.length,"truncated tar header"); const header=bytes.subarray(offset,offset+512);
		if(header.every(v=>v===0)) { need(offset+1024<=bytes.length && bytes.subarray(offset).every(v=>v===0),"invalid tar end"); ended=true; break; }
		need(++count<=10000,"too many tar members");
		const checksum=octal(header.subarray(148,156)); let actual=0;
		for(let i=0;i<512;++i)actual+=i>=148 && i<156?32:header[i];
		need(checksum===actual,"tar checksum mismatch"); need(header.subarray(257,263).equals(Buffer.from("ustar\0")),"unsupported tar format");
		const short=string(header.subarray(0,100)), prefix=string(header.subarray(345,500));
		const name=prefix?`${prefix}/${short}`:short, type=header[156]===0?"0":String.fromCharCode(header[156]);
		const size=octal(header.subarray(124,136)); need(size<=32*1024*1024,"tar member too large");
		const end=offset+512+size, next=offset+512+Math.ceil(size/512)*512;
		need(end<=bytes.length && next<=bytes.length,"truncated tar member");
		need(bytes.subarray(end,next).every(v=>v===0),"invalid tar padding"); const data=bytes.subarray(offset+512,end);
		if(type==="g") {
			// The pinned git archive has one harmless global commit comment. PAX
			// path/link/size overrides and local extensions are not admitted.
			need(name==="pax_global_header" && !names.has(name),"unsupported PAX header"); let at=0;
			while(at<data.length) {
				const space=data.indexOf(32,at); need(space>at,"invalid PAX record"); const lengthText=data.subarray(at,space).toString("ascii"); need(/^[1-9][0-9]*$/.test(lengthText),"invalid PAX length");
				const length=Number(lengthText); need(length>space-at+1 && at+length<=data.length,"truncated PAX record");
				need(/^comment=[^\r\n]*\n$/.test(utf8(data.subarray(space+1,at+length))),"unsupported PAX metadata"); at+=length;
			}
			names.add(name);
		} else {
			need(type==="0" || type==="5","unsupported tar member type/link"); need(string(header.subarray(157,257))==="","tar link target forbidden");
			const canonical=memberPath(name,type==="5"); need(!names.has(canonical),"duplicate tar member"); names.add(canonical);
			if(type==="5")need(size===0,"directory with payload"); else files.set(canonical,Buffer.from(data));
		}
		offset=next;
	}
	need(ended,"missing tar end"); return files;
}

/** Decode only indexed8, noninterlaced source PNGs. tRNS never alters indices. */
export function DecodeTextureSourcePNG(pngBytes) {
	need(pngBytes instanceof Uint8Array && pngBytes.length<=32*1024*1024,"invalid PNG bytes"); const bytes=Buffer.from(pngBytes);
	need(bytes.subarray(0,8).equals(Buffer.from([137,80,78,71,13,10,26,10])),"invalid PNG signature");
	let offset=8,width=0,height=0,plte=null,ended=false,dataStarted=false,dataEnded=false,chunks=0,trns=false;
	const compressed=[];
	while(offset<bytes.length) {
		need(++chunks<=10000 && offset+12<=bytes.length,"truncated PNG chunk"); const length=bytes.readUInt32BE(offset), end=offset+12+length;
		need(end<=bytes.length,"truncated PNG payload"); const type=bytes.toString("latin1",offset+4,offset+8), data=bytes.subarray(offset+8,end-4);
		need(/^[A-Za-z]{4}$/.test(type) && type[2]===type[2].toUpperCase(),"invalid PNG chunk type");
		need(crc32(bytes.subarray(offset+4,end-4))===bytes.readUInt32BE(end-4),"PNG CRC mismatch");
		if(type==="IHDR") {
			need(chunks===1 && length===13,"invalid PNG IHDR"); width=data.readUInt32BE(0); height=data.readUInt32BE(4);
			need(width>0 && height>0 && width<=16384 && height<=16384 && width*height<=32*1024*1024,"PNG dimensions exceed bounds");
			need(data[8]===8 && data[9]===3 && data[10]===0 && data[11]===0 && data[12]===0,"PNG must be indexed8 noninterlaced");
		} else {
			need(width>0,"PNG IHDR missing"); if(dataStarted && type!=="IDAT")dataEnded=true;
			if(type==="PLTE") { need(!plte && !dataStarted && length>=3 && length<=768 && length%3===0,"invalid PNG palette"); plte=Buffer.from(data); }
			else if(type==="IDAT") { need(plte && !dataEnded,"PNG IDAT/palette order"); dataStarted=true; compressed.push(data); }
			else if(type==="tRNS") { need(plte && !dataStarted && !trns && length<=plte.length/3,"invalid PNG transparency metadata"); trns=true; }
			else if(type==="IEND") { need(length===0 && dataStarted && end===bytes.length,"invalid PNG end"); ended=true; offset=end; break; }
			else need(type[0]===type[0].toLowerCase(),`unsupported critical PNG chunk ${type}`);
		}
		offset=end;
	}
	need(ended && offset===bytes.length,"missing PNG end"); const expected=(width+1)*height;
	const input=Buffer.concat(compressed), inflated=inflateSync(input,{maxOutputLength:expected,info:true});
	need(inflated.buffer.length===expected && inflated.engine.bytesWritten===input.length,"invalid PNG inflated data length");
	const rows=inflated.buffer, indices=Buffer.alloc(width*height);
	for(let y=0;y<height;++y) {
		const filter=rows[y*(width+1)]; need(filter<=4,"unsupported PNG filter");
		for(let x=0;x<width;++x) {
			const at=y*width+x, left=x?indices[at-1]:0, up=y?indices[at-width]:0, corner=x && y?indices[at-width-1]:0; let prediction=0;
			if(filter===1)prediction=left; else if(filter===2)prediction=up; else if(filter===3)prediction=Math.floor((left+up)/2);
			else if(filter===4) { const p=left+up-corner,a=Math.abs(p-left),b=Math.abs(p-up),c=Math.abs(p-corner); prediction=a<=b && a<=c?left:b<=c?up:corner; }
			indices[at]=(rows[y*(width+1)+1+x]+prediction)&255; need(indices[at]<plte.length/3,"PNG palette index out of bounds");
		}
	}
	return {width,height,indices,plte};
}

function readRegular(file, limit) {
	need(typeof file==="string" && file.length>0,"input path required"); const fd=fs.openSync(file,fs.constants.O_RDONLY|fs.constants.O_NOFOLLOW);
	try { const stat=fs.fstatSync(fd); need(stat.isFile() && stat.size<=limit,"invalid input file/size"); return fs.readFileSync(fd); } finally { fs.closeSync(fd); }
}
function outputPath(outputDir) {
	need(typeof outputDir==="string" && outputDir.length>0,"output path required"); const out=path.resolve(outputDir);
	try { fs.lstatSync(out); throw new Error("output already exists"); } catch(error) { if(error.code!=="ENOENT")throw error; }
	let at=path.dirname(out);
	while(true) { const stat=fs.lstatSync(at); need(stat.isDirectory() && !stat.isSymbolicLink(),"output ancestor must be a real directory"); const parent=path.dirname(at); if(parent===at)break; at=parent; }
	return out;
}
function paletteSources() {
	const table=readRegular(path.join(ROOT,NATIVE_TABLE.path),1024*1024); need(sha256(table)===NATIVE_TABLE.sha256,"native conversion source hash mismatch");
	const body=utf8(table).match(/_palmap_w2d\[\]\s*=\s*\{([^}]+)\}/); need(body,"native conversion table missing");
	const clean=body[1].replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\//g,""); need(/^[\d,\s]+$/.test(clean),"unsupported conversion table syntax");
	const translation=clean.split(",").map(v=>v.trim()).filter(Boolean).map(Number); need(translation.length===256 && translation.every(v=>Number.isInteger(v) && v>=0 && v<=255),"invalid conversion table");
	translation.splice(227,5,229,230,231,227,228); need(sha256(Buffer.from(translation))===NORMALIZATION,"NML normalization hash mismatch");
	const source=readRegular(path.join(ROOT,NATIVE_PALETTE.path),1024*1024); need(sha256(source)===NATIVE_PALETTE.sha256,"native palette source hash mismatch");
	const palette=utf8(source).match(/static const Palette _palette\s*=\s*\{([\s\S]*?)\};/); need(palette,"native DOS palette missing");
	const entries=palette[1].replace(/\/\/[^\n]*|\/\*[\s\S]*?\*\//g,"").match(/Colour\([^)]*\)|\bM\([^)]*\)/g); need(entries?.length===256 && /^Colour\(0, 0, 0, 0\)$/.test(entries[0]),"invalid DOS palette entries");
	const rgba=Buffer.from(entries.flatMap((entry,i)=> { const v=entry.slice(entry.indexOf("(")+1,-1).split(",").map(n=>Number(n.trim())); need(v.length===(i?3:4) && v.every(n=>Number.isInteger(n) && n>=0 && n<=255),"invalid DOS RGB"); return i?[...v,255]:v; }));
	return {translation,rgba};
}

function tokens(source) {
	const out=[]; const re=/\s+|\/\/[^\n]*|\/\*[\s\S]*?\*\/|"(?:[^"\\]|\\.)*"|\d+|[A-Za-z_]\w*|./gs;
	for(const match of source.matchAll(re)) { const token=match[0]; if(!/^\s|^\/\//.test(token) && !token.startsWith("/*"))out.push(token); }
	return out;
}
function group(ts,start,open,close) {
	need(ts[start]===open,`expected ${open}`); let depth=1;
	for(let i=start+1;i<ts.length;++i) { if(ts[i]===open)++depth; if(ts[i]===close && --depth===0)return {body:ts.slice(start+1,i),next:i+1}; }
	throw new Error(`unterminated ${open}`);
}
function fields(ts) {
	if(!ts.length)return []; const out=[]; let start=0,depth=0;
	for(let i=0;i<ts.length;++i) { if(ts[i]==="(")++depth; if(ts[i]===")")--depth; need(depth>=0,"unbalanced argument"); if(ts[i]==="," && depth===0){out.push(ts.slice(start,i));start=i+1;} }
	need(depth===0,"unbalanced argument"); out.push(ts.slice(start)); need(out.every(v=>v.length),"empty argument"); return out;
}
function expression(ts, environment) {
	let at=0;
	function primary() {
		const t=ts[at++]; if(t==="+" || t==="-") { const v=primary(); need(typeof v==="number","numeric unary required"); return integer(t==="-"?-v:v,"expression"); }
		if(t==="(") { const value=add(); need(ts[at++]===")","unbalanced integer expression"); return value; }
		if(/^\d+$/.test(t??""))return integer(Number(t),"expression");
		if(t?.startsWith('"'))return JSON.parse(t);
		need(Object.hasOwn(environment,t),"unsupported expression or unbound parameter"); return environment[t];
	}
	function mul() { let v=primary(); while(ts[at]==="*") { ++at; const b=primary(); need(typeof v==="number" && typeof b==="number","numeric multiply required"); v=integer(v*b,"multiply"); } return v; }
	function add() { let v=mul(); while(ts[at]==="+" || ts[at]==="-") { const op=ts[at++],b=mul(); need(typeof v==="number" && typeof b==="number","numeric sum required"); v=integer(op==="+"?v+b:v-b,"sum"); } return v; }
	const result=add(); need(at===ts.length,"unsupported expression form"); return result;
}
function definition(ts, keyword, name) {
	let depth=0, anonymous=0; const found=[];
	for(let i=0;i<ts.length;++i) {
		if(ts[i]===keyword && ts[i+1]===name) { need(depth===0,"conditional definitions unsupported"); const args=group(ts,i+2,"(",")"),body=group(ts,args.next,"{","}"); found.push({args:fields(args.body),body:body.body}); }
		if(ts[i]===keyword && ts[i+1]==="(" && (keyword==="replacenew" || keyword==="spriteset")) {
			const args=group(ts,i+1,"(",")"),values=fields(args.body);
			const selected=keyword==="replacenew"?name===`@anonymous:${anonymous++}`:values[0]?.length===1 && values[0][0]===name;
			if(selected){need(depth===0,"conditional definitions unsupported");const body=group(ts,args.next,"{","}");found.push({args:values,body:body.body});}
		}
		if(ts[i]==="{")++depth; if(ts[i]==="}")--depth;
	}
	need(found.length===1,`missing or ambiguous source symbol ${name}`); return found[0];
}
function rect(value) { need(Array.isArray(value) && value.length===4,"rectangle required"); value.forEach(v=>integer(v,"rectangle")); need(value[0]>=0 && value[1]>=0 && value[2]>0 && value[3]>0,"invalid rectangle"); return value; }
function inside(a,b) { return a[0]>=b[0] && a[1]>=b[1] && a[0]+a[2]<=b[0]+b[2] && a[1]+a[3]<=b[1]+b[3]; }

export function ResolveTextureSourceSprite(patch, getMember) {
	const sprite=patch.source_sprite; keys(sprite,["pnml","namespace","symbol","entry_id","variant","resolved_rect","witness"]);
	need(["base_graphics","alternative_sprites","replacenew","spriteset"].includes(sprite.namespace),"unsupported source namespace"); text(sprite.symbol,"source symbol"); integer(sprite.variant,"variant"); rect(sprite.resolved_rect);
	const source=descriptor=> { keys(descriptor,["path","sha256"]); const bytes=getMember(descriptor); const value=utf8(bytes); need(!/^\s*#\s*(if|else|endif|define)/m.test(value),"unsupported source macro/conditional"); return {path:descriptor.path,sha256:descriptor.sha256,tokens:tokens(value)}; };
	const main=source(sprite.pnml); const entry=definition(main.tokens,sprite.namespace,sprite.symbol);
	const args=entry.args; let png,offset=0;
	if(sprite.namespace==="replacenew") {
		need((args.length===2 || args.length===3) && args[0].length===1 && /^[A-Za-z_]\w*$/.test(args[0][0]) && sprite.entry_id===args[0][0],"invalid replacenew feature");
		png=expression(args[1],{}); offset=args.length===3?expression(args[2],{}):0; integer(offset,"replacenew offset"); need(offset>=0,"negative replacenew offset");
	} else if(sprite.namespace==="spriteset") {
		need(args.length===2 && args[0].length===1 && args[0][0]===sprite.symbol && sprite.entry_id===sprite.symbol,"spriteset name mismatch");png=expression(args[1],{});
	} else {
		need(args.length===2 && expression(args[0],{})===sprite.entry_id,"source native entry mismatch"); integer(sprite.entry_id,"native entry"); png=expression(args[1],{});
	}
	need(typeof png==="string","literal PNG binding required");if(png)memberPath(png); const witness=sprite.witness; const sources=new Map([[main.path,main]]);
	if(witness.kind==="literal") { keys(witness,["kind","row"]); integer(witness.row,"literal row"); }
	else {
		keys(witness,["kind","chain"]); need(witness.kind==="template" && Array.isArray(witness.chain) && witness.chain.length>0 && witness.chain.length<=16,"invalid template chain");
		for(const link of witness.chain) { keys(link,["path","sha256","name","parameters","arguments","row"]); need(Array.isArray(link.parameters) && Array.isArray(link.arguments),"invalid template parameters"); const s=source({path:link.path,sha256:link.sha256}); sources.set(s.path,s); }
	}
	const findTemplate=name=> {
		const hits=[];
		for(const s of sources.values())if(s.tokens.some((t,i)=>t==="template" && s.tokens[i+1]===name))hits.push({source:s,...definition(s.tokens,"template",name)});
		need(hits.length===1,`missing or ambiguous template ${name}`); return hits[0];
	};
	function expand(body,environment,file,stack=[],limit=10000) {
		need(stack.length<16,"recursive/too deep source templates"); const rows=[];
		for(let at=0;at<body.length && rows.length<limit;) {
			if(body[at]===";"){++at;continue;}
			if(body[at]==="[") {
				const row=group(body,at,"[","]"), values=fields(row.body); need(values.length>=6 && values.length<=8,"unsupported sprite row");
				const numbers=values.slice(0,6).map(v=>expression(v,environment)); numbers.forEach(v=>integer(v,"sprite row")); let bound=file;
				for(const extra of values.slice(6)) { if(extra.length===1 && (extra[0]==="ANIM" || extra[0]==="NOCROP"))continue; const v=expression(extra,environment); need(typeof v==="string","unsupported sprite row flag"); bound=memberPath(v); }
				rows.push({rect:rect(numbers.slice(0,4)),png:bound,trace:[]}); at=row.next;
			} else {
				const name=body[at]; need(/^[A-Za-z_]\w*$/.test(name??"") && !stack.includes(name),"unsupported source form/recursion"); const call=group(body,at+1,"(",")"),template=findTemplate(name);
				const parameters=template.args.map(p=> { need(p.length===1 && /^[A-Za-z_]\w*$/.test(p[0]),"unsupported template parameter"); return p[0]; });
				const arguments_=fields(call.body).map(v=>expression(v,environment)); need(parameters.length===arguments_.length && new Set(parameters).size===parameters.length,"template argument count");
				const nested=expand(template.body,Object.fromEntries(parameters.map((p,i)=>[p,arguments_[i]])),file,[...stack,name],limit-rows.length);
				for(let i=0;i<nested.length;++i)rows.push({...nested[i],trace:[{path:template.source.path,sha256:template.source.sha256,name,parameters,arguments:arguments_,row:i},...nested[i].trace]}); at=call.next;
			}
			need(rows.length<=10000,"source row expansion exceeds bound");
		}
		return rows;
	}
	// Verify the selected row and all preceding expanded rows needed for its
	// ordinal, without interpreting unrelated later source switches/macros.
	const selected=sprite.variant-offset;need(selected>=0 && selected<10000,"source variant out of bounds");
	const rows=expand(entry.body,{},png,[],selected+1); need(selected<rows.length,"source variant out of bounds"); const row=rows[selected];memberPath(row.png);
	if(witness.kind==="literal")need(witness.row===selected && row.trace.length===0,"literal row witness mismatch"); else need(equal(row.trace,witness.chain),"template resolution witness mismatch");
	need(row.png===patch.source_png.path && equal(row.rect,sprite.resolved_rect),"source PNG binding/resolved rectangle mismatch");
	need(inside(patch.source_rect,row.rect),"crop outside verified sprite bounds");
}

function validateMapping(mapping,getMember) {
	keys(mapping,["schema_version","source","license","patches"]); need(mapping.schema_version===1,"unsupported mapping schema"); keys(mapping.source,["version","commit","archive_sha256","root_prefix"]);
	need(equal(mapping.source,{version:"8.0",commit:COMMIT,archive_sha256:ARCHIVE,root_prefix:PREFIX}),"unpinned source identity/prefix");
	keys(mapping.license,["spdx","authors","files"]); need(mapping.license.spdx==="GPL-2.0-only" && mapping.license.authors==="OpenGFX authors" && Array.isArray(mapping.license.files) && mapping.license.files.length===3,"missing source licence/credits");
	const notices=new Set(); for(const item of mapping.license.files) { keys(item,["path","sha256"]); need(NOTICES.get(item.path)===item.sha256 && !notices.has(item.path),"invalid source notice"); getMember(item); notices.add(item.path); }
	need(Array.isArray(mapping.patches) && mapping.patches.length>0 && mapping.patches.length<=10000,"invalid patch collection"); const ids=new Set();
	for(const p of mapping.patches) {
		keys(p,["id","target","source_png","source_sprite","source_rect","remap","adaptation","transformations"]); need(typeof p.id==="string" && /^[A-Za-z0-9][A-Za-z0-9_.-]{0,127}$/.test(p.id) && !ids.has(p.id),"invalid/duplicate patch ID"); ids.add(p.id);
		keys(p.target,["family","material","state","surface","climates"]); for(const k of ["family","material","state","surface"])text(p.target[k],`target ${k}`);
		need(Array.isArray(p.target.climates) && p.target.climates.length>0 && p.target.climates.every(c=>Number.isInteger(c) && c>=0 && c<4) && new Set(p.target.climates).size===p.target.climates.length,"invalid climates");
		keys(p.source_png,["path","sha256"]); getMember(p.source_png); rect(p.source_rect);
		keys(p.remap,["mode","context","company2"]); need(["Normal","ColourRemap"].includes(p.remap.mode),"unsupported native remap mode"); text(p.remap.context,"native remap context"); need(typeof p.remap.company2==="boolean" && (!p.remap.company2 || (p.remap.mode==="ColourRemap" && p.remap.context!=="identity")),"invalid native 2CC context");
		keys(p.adaptation,["kind","description"]); need(p.adaptation.kind==="material-crop","unsupported adaptation"); text(p.adaptation.description,"material adaptation"); need(Array.isArray(p.transformations) && p.transformations.length===0,"unsupported pixel transformation");
		ResolveTextureSourceSprite(p,getMember);
	}
}

/** Pinned archive + authored verified mapping -> fresh deterministic offline atlas. */
export function CompileTextureAtlas({sourceArchive,mapping,outputDir}) {
	const out=outputPath(outputDir), authored=JSON.parse(utf8(readRegular(mapping,8*1024*1024)));
	const archive=readRegular(sourceArchive,32*1024*1024); need(sha256(archive)===ARCHIVE,"source archive hash mismatch"); const members=ReadTextureSourceTar(archive);
	const getMember=descriptor=> { memberPath(descriptor.path); need(typeof descriptor.sha256==="string" && /^[0-9a-f]{64}$/.test(descriptor.sha256),"member hash required"); const bytes=members.get(PREFIX+descriptor.path); need(bytes && sha256(bytes)===descriptor.sha256,`source member missing/hash mismatch: ${descriptor.path}`); return bytes; };
	validateMapping(authored,getMember); const palette=paletteSources(), images=new Map();
	const patches=structuredClone(authored.patches).sort((a,b)=>Buffer.compare(Buffer.from(a.id),Buffer.from(b.id)));
	let x=0,y=0,rowHeight=0;
	for(const p of patches) {
		if(!images.has(p.source_png.path)) { const image=DecodeTextureSourcePNG(getMember(p.source_png)),hash=sha256(image.plte); need(hash===WINDOWS || hash===DOS,"unsupported source PLTE identity"); images.set(p.source_png.path,{...image,paletteHash:hash,windows:hash===WINDOWS}); }
		const image=images.get(p.source_png.path); need(inside(p.source_rect,[0,0,image.width,image.height]),"crop outside PNG bounds");
		const [, ,w,h]=p.source_rect; need(w+2<=1024 && h+2<=4096,"padded patch exceeds atlas bounds"); if(x+w+2>1024){x=0;y+=rowHeight;rowHeight=0;}
		p.atlas_rect=[x+1,y+1,w,h]; x+=w+2; rowHeight=Math.max(rowHeight,h+2); need(y+rowHeight<=4096,"atlas exceeds height bound");
		p.source_palette={space:image.windows?"NML_LEGACY":"NML_DEFAULT",plte_sha256:image.paletteHash,normalization:image.windows?"windows-to-dos":"identity"};
	}
	let height=1;while(height<y+rowHeight)height*=2;
	const rgba=Buffer.alloc(1024*height*4),coverage=Buffer.alloc(1024*height),indices=Buffer.alloc(1024*height),classes=Buffer.alloc(1024*height);
	for(const p of patches) {
		const image=images.get(p.source_png.path),[sx,sy,w,h]=p.source_rect,[ax,ay]=p.atlas_rect; p.uv_rect=[(ax+.5)/1024,(ay+.5)/height,(ax+w-.5)/1024,(ay+h-.5)/height];
		for(let dy=-1;dy<=h;++dy)for(let dx=-1;dx<=w;++dx) {
			const source=image.indices[(sy+Math.max(0,Math.min(h-1,dy)))*image.width+sx+Math.max(0,Math.min(w-1,dx))],index=image.windows?palette.translation[source]:source,at=(ay+dy)*1024+ax+dx;
			indices[at]=index; coverage[at]=index?255:0; classes[at]=index>=227 && index<=254?2:index>=198 && index<=205 || p.remap.company2 && index>=80 && index<=87?1:0;
			palette.rgba.copy(rgba,at*4,index*4,index*4+4);
		}
	}
	const planes=[["base.rgba8","RGBA8_SRGB",rgba],["base.coverage.r8","R8_UNORM",coverage],["base.palette-index.r8","R8_UNORM",indices],["base.palette-class.r8","R8_UNORM",classes]];
	const manifest={schema_version:1,source:authored.source,license:authored.license,native_palette:{path:NATIVE_PALETTE.path,source_sha256:NATIVE_PALETTE.sha256,rgba_sha256:sha256(palette.rgba)},normalization:{name:"NML0.7.6.translate_w2d",commit:"d9290e685aaab869e30fdc1d1eaad97047a4de46",sha256:NORMALIZATION,native_source:NATIVE_TABLE},atlas:{width:1024,height,gutter:1,planes:planes.map(([file,format,bytes])=>({file,format,bytes:bytes.length,sha256:sha256(bytes)}))},patches};
	const manifestBytes=Buffer.from(JSON.stringify(manifest,null,2)+"\n");
	fs.mkdirSync(out); for(const [file,,bytes] of planes)fs.writeFileSync(path.join(out,file),bytes,{flag:"wx"}); fs.writeFileSync(path.join(out,"source-manifest.json"),manifestBytes,{flag:"wx"});
	return manifest;
}

if(process.argv[1] && path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
	try {
		const args=process.argv.slice(2),names=["--source-archive","--mapping","--output-dir"],options={}; need(args.length===6,"expected --source-archive --mapping --output-dir");
		for(let i=0;i<args.length;i+=2){need(names.includes(args[i]) && !Object.hasOwn(options,args[i]) && args[i+1],"invalid CLI arguments");options[args[i]]=args[i+1];}
		CompileTextureAtlas({sourceArchive:options["--source-archive"],mapping:options["--mapping"],outputDir:options["--output-dir"]});
	} catch(error) { console.error(error.message); process.exitCode=1; }
}
