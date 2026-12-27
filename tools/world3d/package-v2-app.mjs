#!/usr/bin/env node
// OpenTTD-3D, GNU GPL version 2.
import fs from "node:fs";
import path from "node:path";
import crypto from "node:crypto";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { CompilePackFiles } from "./compile-v2-voxel-pack.mjs";
const fail = message => { throw new Error(message); };
const system = file => file.startsWith("/System/Library/") || file.startsWith("/usr/lib/");
const root=path.resolve(path.dirname(fileURLToPath(import.meta.url)),"../..");
const frameworks=["Ogre","OgreHlmsPbs","OgreHlmsUnlit","RenderSystem_Metal"];
const manifestPath="Contents/Resources/World3D/package-manifest.json";
const textureManifestHash="602e307bcb5e023cbb39f446aedfa907705c7c78ab18b025088eea99b1d76b77";
const textureArchiveHash="8dec4a30629464edc81c974f19d00c3c5b1943877d732414758c904634f76f46";
const textureNames=["source-manifest.json","base.rgba8","base.coverage.r8","base.palette-index.r8","base.palette-class.r8"];
const textureSourceNames=["OpenGFX-8.0-source.tar.gz","assets/world3d/v2/textures/surface-map.json","tools/world3d/compile-opengfx-textures.mjs","src/table/palettes.h","src/table/palette_convert.h"];
const textureSourcePayload=new Set(textureSourceNames.map(name=>`Contents/Resources/World3D/TextureSources/${name}`));
export function launchProfile(frontend="voxel-native-v2") {
	if(!["voxel-native-v2","original-ui-voxel-world"].includes(frontend)) fail("unknown frontend profile");
	return {schema_version:1,frontend,pack_id:"m1",renderer_profile:"release"};
}
export function validateProfiles(manifest,installed) {
	const expected=launchProfile(manifest?.frontend);
	const matches=value=>value && Object.keys(value).length===4 && Object.entries(expected).every(([key,item])=>value[key]===item);
	if(!matches(manifest) || !matches(installed))fail("package inventory/profile changed");
	return true;
}
const personalDirectory="Library/Application Support/OpenTTD-Voxel-M1";
const hash=bytes=>crypto.createHash("sha256").update(bytes).digest("hex");
function run(command,args) {
	const r=spawnSync(command,args,{encoding:"utf8",cwd:root,maxBuffer:8*1024*1024});
	if (r.status!==0) fail(`${command} failed (${r.status}): ${r.stderr || r.error || r.stdout}`);
	return r.stdout;
}
function regular(file) { if (!fs.lstatSync(file).isFile() || fs.lstatSync(file).isSymbolicLink()) fail(`regular input required: ${file}`); }
function copy(from,to) { regular(from);fs.mkdirSync(path.dirname(to),{recursive:true});fs.copyFileSync(from,to); }
function texturePath(file,missing=false) {
	const full=path.resolve(file), anchor=path.parse(full).root;let cursor=anchor;
	for(const part of full.slice(anchor.length).split(path.sep)) {
		cursor=path.join(cursor,part);const stat=fs.lstatSync(cursor,{throwIfNoEntry:false});
		if(!stat){if(missing)return full;fail(`texture input missing: ${cursor}`);}
		if(stat.isSymbolicLink())fail(`texture symlink rejected: ${cursor}`);
	}
	return full;
}
function textureRead(base,name,expected) {
	const file=texturePath(path.join(base,name)),stat=fs.lstatSync(file);
	if(!stat.isFile() || !stat.size || stat.size>64*1024*1024)fail(`texture file bound rejected: ${name}`);
	const bytes=fs.readFileSync(file);if(hash(bytes)!==expected)fail(`texture hash rejected: ${name}`);return bytes;
}
function textureEntries(manifest) {
	const entries=textureNames.map((name,i)=>({from:`assets/world3d/v2/textures/${name}`,to:`World3D/Textures/${name}`,sha:i?manifest.atlas.planes[i-1].sha256:textureManifestHash}));
	const sources=[
		["build/v2/W43-003/opengfx-reference.tar.gz",textureArchiveHash],
		[textureSourceNames[1],"5a7c32eea760066b5ce76bfcdba40b04fbb708188bb6da77dcd38239f00beba1"],
		[textureSourceNames[2],"cb2f0caa5f7c87c3ffaf9036432fed75779bdc3994b0bd4c8d3c768e508b5d66"],
		[textureSourceNames[3],manifest.native_palette.source_sha256],
		[textureSourceNames[4],manifest.normalization.native_source.sha256],
	];
	for(let i=0;i<sources.length;++i)entries.push({from:sources[i][0],to:`World3D/TextureSources/${textureSourceNames[i]}`,sha:sources[i][1]});
	for(const [i,name] of ["OpenGFX-README.md","OpenGFX-LICENSE.txt","OpenGFX-authoroverview.csv"].entries())
		entries.push({from:`assets/world3d/v2/m1/reference/${name}`,to:`Notices/${name}`,sha:manifest.license.files[i].sha256});
	return entries;
}
function textureFiles(base,relative="") {
	return fs.readdirSync(path.join(base,relative),{withFileTypes:true}).flatMap(entry=>{
		const name=path.join(relative,entry.name);if(entry.isSymbolicLink())fail("texture closure symlink rejected");
		if(entry.isDirectory())return textureFiles(base,name);if(!entry.isFile())fail("nonregular texture closure");return [name];
	});
}
export function verifyOpenGfxTextures(resources) {
	texturePath(resources);const manifest=JSON.parse(textureRead(resources,"World3D/Textures/source-manifest.json",textureManifestHash));
	const entries=textureEntries(manifest);for(const entry of entries)textureRead(resources,entry.to,entry.sha);
	for(const directory of ["World3D/Textures","World3D/TextureSources"]) {
		const prefix=directory+"/",expected=entries.filter(entry=>entry.to.startsWith(prefix)).map(entry=>entry.to.slice(prefix.length)).sort();
		if(JSON.stringify(textureFiles(path.join(resources,directory)).sort())!==JSON.stringify(expected))fail("texture closure contains extra files");
	}
	return {schema_version:1,manifest_sha256:textureManifestHash,source_archive_sha256:textureArchiveHash};
}
export function stageOpenGfxTextures({sourceRoot,resources}) {
	const source=path.resolve(sourceRoot),destination=path.resolve(resources);
	if(source!==root && !source.startsWith(root+path.sep) || !destination.startsWith(path.join(root,"build/v2")+path.sep))fail("texture staging must stay below the repository");
	texturePath(source);texturePath(destination,true);
	const manifest=JSON.parse(textureRead(source,"assets/world3d/v2/textures/source-manifest.json",textureManifestHash));
	const payload=textureEntries(manifest).map(entry=>({...entry,bytes:textureRead(source,entry.from,entry.sha)}));
	for(const entry of payload){const file=texturePath(path.join(destination,entry.to),true);if(fs.lstatSync(file,{throwIfNoEntry:false}))fail("texture destination already exists");}
	for(const entry of payload){const file=path.join(destination,entry.to);fs.mkdirSync(path.dirname(file),{recursive:true});fs.writeFileSync(file,entry.bytes,{flag:"wx"});}
	return verifyOpenGfxTextures(destination);
}
function inspectMachO(file,relative) {
	const load=run("/usr/bin/otool",["-l",file]);
	const ids=run("/usr/bin/otool",["-D",file]).split("\n").slice(1).map(s=>s.trim());
	return {file:relative,architectures:run("/usr/bin/lipo",["-archs",file]).trim().split(/\s+/u),
		minimum:load.match(/\bminos (\d+(?:\.\d+)+)/u)?.[1] ?? load.match(/cmd LC_VERSION_MIN_MACOSX[\s\S]*?\bversion (\d+(?:\.\d+)+)/u)?.[1],
		rpaths:[...load.matchAll(/cmd LC_RPATH\n[^\n]*\n\s*path (.+) \(offset \d+\)/gu)].map(m=>m[1]),
		dependencies:run("/usr/bin/otool",["-L",file]).split("\n").slice(1).filter(s=>s.trim()).map(s=>s.trim().replace(/ \(compatibility version .*$/u,"")).filter(s=>!ids.includes(s))};
}
function nativeFiles() { return ["Contents/MacOS/openttd","Contents/PlugIns/world3d_candidate_bridge.dylib",...frameworks.map(f=>`Contents/Frameworks/${f}.framework/Versions/3.0/${f}`)]; }
function fixLinks(app,relative) {
	const file=path.join(app,relative), report=inspectMachO(file,relative);
	for (const dependency of report.dependencies) {
		if (system(dependency)) continue;
		const match=dependency.match(/(?:^|\/)(Ogre|OgreHlmsPbs|OgreHlmsUnlit|RenderSystem_Metal)\.framework\//u);
		if (!match) fail(`unapproved runtime dependency: ${dependency}`);
		const target=`@executable_path/../Frameworks/${match[1]}.framework/Versions/3.0/${match[1]}`;
		if (target!==dependency) run("/usr/bin/install_name_tool",["-change",dependency,target,file]);
	}
	for (const rpath of report.rpaths) run("/usr/bin/install_name_tool",["-delete_rpath",rpath,file]);
}
export function validateTreeProfile(manifest,plist) {
	const enabled="render_trees" in manifest?manifest.render_trees:true, disabled="World3DDiagnosticNoTrees" in plist?plist.World3DDiagnosticNoTrees:false;
	if(typeof enabled!=="boolean" || typeof disabled!=="boolean" || enabled===disabled)fail("tree rendering profile changed");
}
export function stageV2({runtime,build,output,frontend="voxel-native-v2",trees="enabled"}) {
	const profile=launchProfile(frontend), original=frontend==="original-ui-voxel-world";
	if(!["enabled","disabled"].includes(trees) || trees==="disabled" && !original)fail("invalid tree rendering profile");
	if (fs.existsSync(output)) fail("output already exists; preserve previous app");
	for (const file of [path.join(build,"openttd"),path.join(build,"world3d_candidate_bridge.dylib"),path.join(runtime,"Contents/Info.plist")]) regular(file);
	for (const input of [runtime,build]) if (!fs.realpathSync(input).startsWith(root+path.sep)) fail("input outside repository");
	const cache=path.join(build,"CMakeCache.txt");regular(cache);
	if (!fs.readFileSync(cache,"utf8").split(/\r?\n/u).includes(`PERSONAL_DIR:STRING=${personalDirectory}`))
		fail("M1 requires its approved Application Support personal directory");
	const destination=path.resolve(output);
	if (!destination.startsWith(path.join(root,"build/v2")+path.sep) || !destination.endsWith(".app")) fail("output must be a new task-owned build/v2 app");
	const source=path.join(root,"assets/world3d/v2/m1"), scratch="build/v2/W38-004/packs";
	CompilePackFiles({source:"assets/world3d/v2/m1/menu.vox.json",provenance:"assets/world3d/v2/m1/provenance.json",output:scratch+"/menu.pack.json"});
	run(process.execPath,["tools/world3d/compile-v2-vegetation.mjs",scratch]);
	const pngArchive=fs.readFileSync(path.join(root,"build/v2/W38-004/libpng-1.6.58.tar.xz"));
	if (hash(pngArchive)!=="28eb403f51f0f7405249132cecfe82ea5c0ef97f1b32c5a65828814ae0d34775") fail("libpng source pin mismatch");
	const resource=path.join(destination,"Contents/Resources"), oldResource=path.join(runtime,"Contents/Resources");
	const opengfx=original?stageOpenGfxTextures({sourceRoot:root,resources:resource}):undefined;
	copy(path.join(build,"openttd"),path.join(destination,"Contents/MacOS/openttd"));
	copy(path.join(build,"world3d_candidate_bridge.dylib"),path.join(destination,"Contents/PlugIns/world3d_candidate_bridge.dylib"));
	for (const name of frameworks) fs.cpSync(path.join(runtime,`Contents/Frameworks/${name}.framework`),path.join(destination,`Contents/Frameworks/${name}.framework`),{recursive:true,verbatimSymlinks:true,filter:f=>!path.relative(path.join(runtime,"Contents/Frameworks"),f).split(path.sep).some(p=>["Headers","_CodeSignature",".DS_Store"].includes(p))});
	const lock=JSON.parse(fs.readFileSync(path.join(root,"tools/world3d/opengfx-8.0.lock.json"))), standard=JSON.parse(fs.readFileSync(path.join(root,"tools/world3d/openttd-standard-baseset-allowlist.json")));
	for (const entry of lock.files) {
		const original=path.join(root,lock.source_directory,entry.path);
		if (hash(fs.readFileSync(original))!==entry.sha256) fail("OpenGFX source pin mismatch");
		copy(original,path.join(resource,"baseset",entry.path));
	}
	for (const name of standard.files) copy(path.join(build,"baseset",name),path.join(resource,"baseset",name));
	for (const name of fs.readdirSync(path.join(build,"lang")).filter(n=>n.endsWith(".lng"))) copy(path.join(build,"lang",name),path.join(resource,"lang",name));
	for (const name of ["hlms-cache-manifest-v1.txt","hlms-manifest-v1.txt","hlmsDiskCache-release-pbs-v1.bin","hlmsDiskCache-release-unlit-v1.bin"])
		copy(path.join(oldResource,"World3D",name),path.join(resource,"World3D",name));
	const mediaManifest=fs.readFileSync(path.join(resource,"World3D/hlms-manifest-v1.txt"),"utf8").trim().split("\n");
	if (mediaManifest[0]!=="W02-HLMS-MANIFEST 1" || mediaManifest[1]!=="count 47" || mediaManifest.length!==49) fail("HLMS closure header/count rejected");
	for (const entry of mediaManifest.slice(2)) {
		const match=entry.match(/^(Hlms\/(?:Common|Pbs|Unlit)\/[A-Za-z0-9_./-]+) ([a-f0-9]{64})$/u);
		if (!match || match[1].split("/").includes("..")) fail("HLMS path rejected");
		const input=path.join(oldResource,"Media",match[1]);if(hash(fs.readFileSync(input))!==match[2])fail("HLMS hash rejected");
		copy(input,path.join(resource,"Media",match[1]));
	}
	for (const name of ["menu.pack.json","trees-lod0.pack.json","trees-lod1.pack.json","trees-lod2.pack.json","trees.mapping.json","trees.manifest.json"])
		copy(path.join(root,scratch,name),path.join(resource,"World3D",name));
	for (const name of ["terrain.vox.json","terrain.provenance.json","water.vox.json","water.provenance.json","road.vox.json","road.provenance.json","trees.provenance.json"])
		copy(path.join(original && name==="road.vox.json"?path.join(root,"assets/world3d/v2/roads"):source,name),path.join(resource,"World3D",name));
	if(original) {
		copy(path.join(root,"assets/world3d/v2/rail/base.vox.json"),path.join(resource,"World3D/rail.vox.json"));
		copy(path.join(root,"assets/world3d/v2/bridges/base.vox.json"),path.join(resource,"World3D/bridges.vox.json"));
		copy(path.join(root,"assets/world3d/v2/facilities/rail.vox.json"),path.join(resource,"World3D/rail-facilities.vox.json"));
		copy(path.join(root,"assets/world3d/v2/facilities/road.vox.json"),path.join(resource,"World3D/road-facilities.vox.json"));
		copy(path.join(root,"assets/world3d/v2/facilities/water-air.vox.json"),path.join(resource,"World3D/water-air-facilities.vox.json"));
		copy(path.join(root,"assets/world3d/v2/facilities/provenance.json"),path.join(resource,"World3D/facilities.provenance.json"));
		copy(path.join(root,"assets/world3d/v2/structures/towns.vox.json"),path.join(resource,"World3D/towns.vox.json"));
		copy(path.join(root,"assets/world3d/v2/structures/town-coverage.json"),path.join(resource,"World3D/town.coverage.json"));
		copy(path.join(root,"assets/world3d/v2/structures/industries.vox.json"),path.join(resource,"World3D/industries.vox.json"));
		copy(path.join(root,"assets/world3d/v2/structures/industry-coverage.json"),path.join(resource,"World3D/industry.coverage.json"));
		copy(path.join(root,"assets/world3d/v2/structures/objects.vox.json"),path.join(resource,"World3D/objects.vox.json"));
		copy(path.join(root,"assets/world3d/v2/structures/object-coverage.json"),path.join(resource,"World3D/object.coverage.json"));
		copy(path.join(root,"assets/world3d/v2/structures/provenance.json"),path.join(resource,"World3D/structures.provenance.json"));
		copy(path.join(root,"assets/world3d/v2/scenery/base.vox.json"),path.join(resource,"World3D/scenery.vox.json"));
		copy(path.join(root,"assets/world3d/v2/scenery/coverage.json"),path.join(resource,"World3D/scenery.coverage.json"));
		copy(path.join(root,"assets/world3d/v2/scenery/provenance.json"),path.join(resource,"World3D/scenery.provenance.json"));
		copy(path.join(root,"assets/world3d/v2/roads/provenance.json"),path.join(resource,"World3D/road.provenance.json"));
		copy(path.join(root,"assets/world3d/v2/roads/coverage.json"),path.join(resource,"World3D/road.coverage.json"));
		copy(path.join(root,"assets/world3d/v2/catalog/catalog.pack"),path.join(resource,"World3D/catalog.pack"));
		copy(path.join(root,"assets/world3d/v2/catalog/provenance.json"),path.join(resource,"World3D/catalog.provenance.json"));
		const hires=path.join(root,"assets/world3d/v2/catalog/hires"),digest=(name,key)=>{const file=fs.openSync(name),head=Buffer.alloc(16);fs.readSync(file,head,0,16,0);const json=Buffer.alloc(head.readUInt32LE(8));fs.readSync(file,json,0,json.length,16);fs.closeSync(file);return JSON.parse(json)[key];};
		if(!fs.existsSync(path.join(hires,"catalog-hires.pack"))) console.warn("32-bit textures are missing, only the original ones are packed; build them with tools/world3d/build-hires-catalog.py");
		else {
			if(digest(path.join(hires,"catalog-hires.pack"),"source_fnv64")!==digest(path.join(root,"assets/world3d/v2/catalog/catalog.pack"),"payload_fnv64")) throw new Error("32-bit textures belong to another catalog.pack; run tools/world3d/build-hires-catalog.py");
			for (const name of ["catalog-hires.pack","catalog-hires-2x.tex","catalog-hires-15x.tex"]) copy(path.join(hires,name),path.join(resource,"World3D",name));
		}
	}
	copy(path.join(source,"provenance.json"),path.join(resource,"World3D/menu.provenance.json"));
	copy(path.join(root,"THIRD_PARTY_WORLD3D.md"),path.join(resource,"World3D/THIRD_PARTY_WORLD3D.md"));
	for (const name of ["COPYING.md","CREDITS.md"]) copy(path.join(root,name),path.join(resource,"Notices",name));
	if(!original)for (const name of ["OpenGFX-LICENSE.txt","OpenGFX-README.md","OpenGFX-authoroverview.csv"]) copy(path.join(source,"reference",name),path.join(resource,"Notices",name));
	copy(path.join(root,"build/v2/W38-004/libpng-1.6.58/LICENSE"),path.join(resource,"Notices/libpng-LICENSE.txt"));
	copy(path.join(root,"os/macosx/openttd.icns"),path.join(resource,"OpenTTD.icns"));
	fs.writeFileSync(path.join(resource,"World3D/frontend-v2.json"),JSON.stringify(profile,null,2)+"\n");
	fs.writeFileSync(path.join(destination,"Contents/Info.plist"),`<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>openttd</string>
<key>CFBundleIdentifier</key><string>${original?"org.openttd.voxel.originalui.local":"org.openttd.voxel.m1.local"}</string>
<key>CFBundleName</key><string>${original?"OpenTTD-3D":"OpenTTD Voxel M1"}</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleVersion</key><string>0.1.0</string>
<key>CFBundleShortVersionString</key><string>0.1.0</string>
<key>CFBundleIconFile</key><string>OpenTTD.icns</string>
<key>NSHighResolutionCapable</key><true/>
<key>NSPrincipalClass</key><string>NSApplication</string>
<key>World3DDiagnosticNoTrees</key><${trees==="disabled"?"true":"false"}/>
<key>LSMinimumSystemVersion</key><string>13.0</string>
</dict></plist>\n`);
	const natives=nativeFiles();for(const file of natives) fixLinks(destination,file);
	const files=[...inventory(destination),manifestPath].sort();validatePayload(files);
	const native=natives.map(f=>inspectMachO(path.join(destination,f),f));for(const report of native)validateMachOReport(report,new Set(files));
	fs.writeFileSync(path.join(destination,manifestPath),JSON.stringify({schema_version:original?2:1,kind:original?"original-ui-voxel-local-preview":"voxel-m1-local-preview",frontend:profile,render_trees:trees!=="disabled",files,native,opengfx_textures:opengfx,
		libpng:{version:"1.6.58",linkage:"static",source_sha256:hash(pngArchive),license:"libpng-2.0"},signing:"local-ad-hoc-not-notarized"},null,2)+"\n");
	for(const name of frameworks)run("/usr/bin/codesign",["--force","--sign","-",path.join(destination,`Contents/Frameworks/${name}.framework`)]);
	run("/usr/bin/codesign",["--force","--sign","-",path.join(destination,"Contents/PlugIns/world3d_candidate_bridge.dylib")]);
	run("/usr/bin/codesign",["--force","--sign","-",destination]);
	return verifyV2(destination);
}
export function verifyV2(app) {
	const manifest=JSON.parse(fs.readFileSync(path.join(app,manifestPath))), files=inventory(app);
	validateTreeProfile(manifest,JSON.parse(run("/usr/bin/plutil",["-convert","json","-o","-",path.join(app,"Contents/Info.plist")])));
	validatePayload(files);
	if (JSON.stringify(files)!==JSON.stringify(manifest.files)) fail("package inventory/profile changed");
	validateProfiles(manifest.frontend,JSON.parse(fs.readFileSync(path.join(app,"Contents/Resources/World3D/frontend-v2.json"))));
	if(manifest.schema_version===2) {
		if(manifest.frontend.frontend!=="original-ui-voxel-world")fail("texture package requires the original UI profile");
		const actual=verifyOpenGfxTextures(path.join(app,"Contents/Resources")),declared=manifest.opengfx_textures;
		if(!declared || Object.keys(declared).length!==3 || Object.entries(actual).some(([key,value])=>declared[key]!==value))fail("texture package metadata rejected");
	}
	const reports=nativeFiles().map(f=>inspectMachO(path.join(app,f),f));for(const report of reports)validateMachOReport(report,new Set(files));
	for(const required of ["Contents/Resources/Notices/COPYING.md","Contents/Resources/Notices/libpng-LICENSE.txt","Contents/Resources/World3D/THIRD_PARTY_WORLD3D.md"])
		if(!files.includes(required))fail("package notice missing");
	run("/usr/bin/codesign",["--verify","--deep","--strict",app]);
	return {result:"pass",app,files:files.length,render_trees:manifest.render_trees ?? true,native:reports,signing:"local-ad-hoc-not-notarized"};
}

export function validateMachOReport(report, packaged) {
	if (report.architectures.join() !== "arm64" || !/^\d+\.\d+(?:\.\d+)?$/u.test(report.minimum ?? "") ||
		Number(report.minimum.split(".")[0]) > 13 || Number(report.minimum.split(".")[0]) === 13 && report.minimum.split(".").slice(1).some(n=>Number(n)>0)) fail("Mach-O architecture/minimum OS rejected");
	if (report.rpaths.length) fail("unexpected runtime search path");
	for (const dependency of report.dependencies) {
		if (system(dependency)) continue;
		if (!dependency.startsWith("@executable_path/../")) fail(`external runtime dependency: ${dependency}`);
		const relative=path.posix.normalize("Contents/MacOS/"+dependency.slice("@executable_path/".length));
		if (!packaged.has(relative)) fail(`missing packaged dependency: ${dependency}`);
	}
	return true;
}
export function validatePayload(files) {
	for (const file of files) {
		if(file.startsWith("Contents/Resources/World3D/TextureSources/")) {
			if(textureSourcePayload.has(file))continue;fail(`unapproved corresponding source: ${file}`);
		}
		if (file.startsWith("Contents/Frameworks/") && !frameworks.map(f=>f+".framework").includes(file.split("/")[2]) ||
			file.startsWith("Contents/PlugIns/") && file!=="Contents/PlugIns/world3d_candidate_bridge.dylib") fail(`unapproved runtime library: ${file}`);
		if (!file.startsWith("Contents/") || file.split("/").some(p=>["..",".","src","tests","tmp","evidence","Headers","_CodeSignature",".DS_Store"].includes(p)) ||
			/\.(?:cpp|h|mm|mjs|log|jsonl)$/u.test(file) || file.startsWith("Contents/MacOS/") && file!=="Contents/MacOS/openttd") fail(`non-runtime payload: ${file}`);
	}
	return true;
}
/** Inspect real filesystem links without following directory aliases recursively. */
export function inventory(directory) {
	const base=fs.realpathSync(directory), files=[];
	function visit(relative) {
		for (const name of fs.readdirSync(path.join(base,relative)).sort()) {
			if (name==="_CodeSignature") continue;
			const child=path.join(relative,name), full=path.join(base,child), stat=fs.lstatSync(full);
			if (stat.isSymbolicLink()) {
				const target=fs.realpathSync(full);
				if (!target.startsWith(base+path.sep) || path.isAbsolute(fs.readlinkSync(full))) fail("package symlink escape");
				files.push(child);
			} else if (stat.isDirectory()) visit(child);
			else if (stat.isFile()) files.push(child);
			else fail("nonregular package payload");
		}
	}
	visit(""); return files.sort();
}

if (process.argv[1] && path.resolve(process.argv[1])===fileURLToPath(import.meta.url)) {
	try {
		const args=process.argv.slice(2);
		if (args.length===2 && args[0]==="--check") console.log(JSON.stringify(verifyV2(path.resolve(args[1])),null,2));
		else {
			if (![6,8,10].includes(args.length)) fail("usage: --runtime <accepted.app> --build <release-dir> --output <new.app> [--frontend original-ui-voxel-world] [--trees enabled|disabled] | --check <app>");
			const options={};for(let i=0;i<args.length;i+=2) {
				const key=args[i].slice(2);if(!["runtime","build","output","frontend","trees"].includes(key)||key in options)fail("invalid packaging argument");options[key]=["frontend","trees"].includes(key)?args[i+1]:path.resolve(args[i+1]);
			}
			console.log(JSON.stringify(stageV2(options),null,2));
		}
	} catch(error) { console.error(error.message);process.exitCode=1; }
}
