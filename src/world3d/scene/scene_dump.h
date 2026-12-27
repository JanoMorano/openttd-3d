/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_SCENE_DUMP_H
#define WORLD3D_SCENE_SCENE_DUMP_H
#include "scene_registry.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Scene {
inline Backend::Result<std::string> DumpScene(const SceneRegistry &registry)
{
	using nlohmann::json; using namespace Backend;
	const auto admitted=registry.Admit(); if (!admitted) return admitted.GetError();
	if (!registry.valid) return Error(ErrorCategory::Internal,"cannot dump failed scene");
	const auto point=[](Vec3 p) { return json::array({p.x,p.y,p.z}); };
	const auto points=[&](const std::vector<Vec3> &data) { json result=json::array(); for (auto p:data) result.push_back(point(p)); return result; };
	const auto id=[](RenderObjectKey key) { return json::array({static_cast<unsigned>(key.category),key.authoritative_id,key.generation}); };
	std::map<std::string,json> meshes,materials;
	std::map<uint64_t,std::string> mesh_keys,material_keys;
	const auto add=[&](MeshHandle mh,MaterialHandle dh) -> Status {
		if (!mesh_keys.contains(mh.Value())) {
			const auto recorded=registry.backend.Meshes()->RecordedDescriptor(mh); if (!recorded) return recorded.GetError();
			const auto info=registry.backend.Meshes()->Info(mh); if (!info) return info.GetError();
			const auto &m=*recorded.Value();
			json data{{"positions",points(m.positions)},{"normals",points(m.normals)},{"uv0",m.uv0},{"colours",m.colours},{"company_mask",m.company_mask},{"tangents",m.tangents},{"indices",m.indices},
				{"bounds",json::array({point(m.bounds.min),point(m.bounds.max)})},{"dynamic",info.Value().dynamic},{"index_bits",info.Value().index_width==IndexWidth::Bits16?16:32},{"vertex_stride",info.Value().vertex_stride}};
			const auto key=data.dump(); mesh_keys[mh.Value()]=key; meshes.try_emplace(key,std::move(data));
		}
		if (!material_keys.contains(dh.Value())) {
			const auto info=registry.backend.Materials()->Info(dh); if (!info) return info.GetError(); const auto &m=info.Value().descriptor;
			json data{{"mode",static_cast<unsigned>(m.mode)},{"base_colour",m.base_colour},{"texture",nullptr},{"roughness",m.roughness},{"metalness",m.metalness},{"alpha_cutoff",m.alpha_cutoff},
				{"double_sided",m.double_sided},{"cast_shadows",m.cast_shadows},{"receive_shadows",m.receive_shadows}};
			const auto key=data.dump(); material_keys[dh.Value()]=key; materials.try_emplace(key,std::move(data));
		}
		return Status::Ok();
	};
	for (const auto &[key,entry]:registry.objects) { const auto status=add(entry.descriptor.mesh,entry.descriptor.material); if (!status) return status.GetError(); }
	for (const auto &[key,entry]:registry.batches) { const auto status=add(key.mesh,key.material); if (!status) return status.GetError(); }
	json root{{"schema",1},{"revision",registry.revision},{"meshes",json::array()},{"materials",json::array()},{"objects",json::array()},{"batches",json::array()}};
	std::map<std::string,size_t> mesh_ids,material_ids;
	for (const auto &[key,data]:meshes) { mesh_ids[key]=root["meshes"].size(); root["meshes"].push_back(data); }
	for (const auto &[key,data]:materials) { material_ids[key]=root["materials"].size(); root["materials"].push_back(data); }
	for (const auto &[key,entry]:registry.objects) {
		const auto &d=entry.descriptor; const auto &t=d.transform;
		root["objects"].push_back({{"id",id(key)},{"mesh",mesh_ids.at(mesh_keys.at(d.mesh.Value()))},{"material",material_ids.at(material_keys.at(d.material.Value()))},{"layer",static_cast<unsigned>(d.layer)},
			{"transform",{{"translation",point(t.translation)},{"rotation",json::array({t.rotation.x,t.rotation.y,t.rotation.z,t.rotation.w})},{"scale",point(t.scale)}}}});
	}
	std::map<std::string,json> batches;
	for (const auto &[key,entry]:registry.batches) {
		json batch{{"mesh",mesh_ids.at(mesh_keys.at(key.mesh.Value()))},{"material",material_ids.at(material_keys.at(key.material.Value()))},{"layer",static_cast<unsigned>(key.layer)},
			{"cast_shadows",key.cast_shadows},{"receive_shadows",key.receive_shadows},{"lod",static_cast<unsigned>(key.lod)},{"instances",json::array()}};
		for (const auto &instance:entry.batch.instances) {
			const auto &k=instance.object_id; const uint64_t generation=uint64_t(k[2])|(uint64_t(k[3])<<32);
			batch["instances"].push_back({{"id",json::array({k[0],k[1],generation})},{"transform",instance.transform},{"colour",instance.colour},{"company_colour",instance.company_colour}});
		}
		const auto canonical=batch.dump(); batches.emplace(canonical,std::move(batch));
	}
	for (const auto &[key,data]:batches) root["batches"].push_back(data);
	return root.dump();
}
}
#endif
