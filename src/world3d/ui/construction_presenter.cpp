/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "construction_presenter.h"
#include "../../tilearea_type.h"
#include "../../strings_func.h"
#include "../../table/strings.h"
#include <set>
namespace World3D::UI {
Backend::Result<ConstructionPreview> NativeConstructionPresenter::Query(const Frontend::ConstructionIntent &intent, Frontend::SceneStamp stamp,
	std::span<const Frontend::PresentedPickTriangle> facets) const
{
	if (this->owner != std::this_thread::get_id()) return Backend::Error(Backend::ErrorCategory::Internal, "construction preview requires native owner");
	if (!stamp.surface_generation || !stamp.scene_revision || stamp.world_epoch != intent.epoch)
		return Backend::Error(Backend::ErrorCategory::InvalidData, "construction preview stamp mismatch");
	auto query = this->commands.QueryConstruction(intent);
	if (query.disposition == Frontend::ConstructionDisposition::Rejected)
		return Backend::Error(Backend::ErrorCategory::InvalidData, "construction preview intent rejected");
	ConstructionPreview out{intent, std::move(query), stamp, {}, {}, {}, {}};
	std::set<Picking::PickTile> tiles;
	std::visit([&](const auto &action) {
		using T = std::decay_t<decltype(action)>;
		if constexpr (std::is_same_v<T, Frontend::TerraformIntent>) {
			tiles.insert(action.tile);
		} else if constexpr (std::is_same_v<T, Frontend::FacilityIntent>) {
			const auto occupied=Frontend::ReadNativeFacilityFootprint(action);tiles.insert(occupied.begin(),occupied.end());
		} else {
			const bool diagonal=[&]{if constexpr(std::is_same_v<T,Frontend::BridgeIntent> || std::is_same_v<T,Frontend::FacilityIntent>)return false;else return action.diagonal;}();
			auto end=action.end;
			if constexpr(std::is_same_v<T,Frontend::BridgeIntent>)if(action.operation==Frontend::BridgeOperation::Tunnel && out.query.route_end)end=*out.query.route_end;
			for (const TileIndex tile : CreateOrthoDiagonalArea(TileXY(end.x, end.y), TileXY(action.start.x, action.start.y), diagonal)) { tiles.insert({TileX(tile), TileY(tile)}); }
		}
	}, intent.action);
	std::set<Picking::PickTile> coverage;
	if(const auto *facility=std::get_if<Frontend::FacilityIntent>(&intent.action);facility && facility->coverage && !tiles.empty()) {
		const auto &extra=*facility->coverage;
		if(extra.extra_width>=0 && extra.extra_height>=0) {
			uint32_t min_x=UINT32_MAX,min_y=UINT32_MAX,max_x=0,max_y=0;for(const auto &tile:tiles){min_x=std::min(min_x,tile.x);min_y=std::min(min_y,tile.y);max_x=std::max(max_x,tile.x);max_y=std::max(max_y,tile.y);}
			const auto left=std::clamp<int64_t>(int64_t(min_x)+extra.left,0,Map::SizeX()),top=std::clamp<int64_t>(int64_t(min_y)+extra.top,0,Map::SizeY());
			const auto right=std::clamp<int64_t>(int64_t(max_x)+1+extra.left+extra.extra_width,0,Map::SizeX()),bottom=std::clamp<int64_t>(int64_t(max_y)+1+extra.top+extra.extra_height,0,Map::SizeY());
			for(int64_t x=left;x<right;++x)for(int64_t y=top;y<bottom;++y){const Picking::PickTile tile{uint32_t(x),uint32_t(y)};if(!tiles.contains(tile))coverage.insert(tile);}
		}
	}
	out.coverage.assign(coverage.begin(),coverage.end());
	const bool failed = out.query.cost.Failed();
	if (failed && out.query.error_tile) tiles.insert(*out.query.error_tile);
	out.affected.assign(tiles.begin(), tiles.end());
	if (failed) {
		const auto &encoded = out.query.cost.GetEncodedMessage();
		out.lines.push_back(encoded.empty() ? GetString(out.query.cost.GetErrorMessage() == INVALID_STRING_ID ? STR_ERROR_CAN_T_DO_THIS : out.query.cost.GetErrorMessage()) : encoded.GetDecodedString());
		if (out.query.cost.GetExtraErrorMessage() != INVALID_STRING_ID) out.lines.push_back(GetString(out.query.cost.GetExtraErrorMessage()));
	} else {
		const auto cost = out.query.cost.GetCost();
		out.lines.push_back(GetString(cost < 0 ? STR_MESSAGE_ESTIMATED_INCOME : STR_MESSAGE_ESTIMATED_COST, cost < 0 ? -cost : cost));
	}
	Scene::MeshDescriptor mesh;
	const std::array<float, 4> owned_colour = failed ? std::array<float,4>{1,.1f,.1f,1} : std::array<float,4>{.1f,1,.2f,1};
	auto colour=owned_colour;
	const auto face = [&](Vec3 a, Vec3 b, Vec3 c) {
		const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z}, v{c.x-a.x,c.y-a.y,c.z-a.z};
		Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
		const float length = std::sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
		if (!std::isfinite(length) || length == 0) return false;
		n = {n.x/length,n.y/length,n.z/length};
		for (const auto p : {a,b,c}) {
			if (mesh.positions.empty()) mesh.bounds = {p,p};
			mesh.bounds.min = {std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};
			mesh.bounds.max = {std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};
			mesh.indices.push_back(mesh.positions.size()); mesh.positions.push_back(p); mesh.normals.push_back(n);
			mesh.uv0.push_back({0,0}); mesh.colours.push_back(colour); mesh.company_mask.push_back(0);
		}
		return true;
	};
	for (const auto &facet : facets) {
		if (!facet.visible || facet.layer != Picking::PickLayer::Terrain || facet.key.category != RenderObjectCategory::Tile ||
			!facet.key.IsValid() || facet.key.generation != intent.epoch || (!tiles.contains(facet.tile) && !coverage.contains(facet.tile))) continue;
		colour=tiles.contains(facet.tile)?owned_colour:std::array<float,4>{.1f,.4f,1,1};
		auto low = facet.positions;
		for (auto &p : low) { if (!IsFinite(p)) return Backend::Error(Backend::ErrorCategory::InvalidData, "nonfinite preview facet"); p.y += .02f; }
		const float up = (low[1].z-low[0].z)*(low[2].x-low[0].x)-(low[1].x-low[0].x)*(low[2].z-low[0].z);
		if (up == 0) continue; // Vertical skirts have no placement surface.
		if (up < 0) std::swap(low[1],low[2]);
		auto high = low; for (auto &p : high) p.y += .05f;
		const size_t before = mesh.positions.size();
		bool valid = face(high[0],high[1],high[2]) && face(low[2],low[1],low[0]);
		for (size_t i=0; i<3 && valid; ++i) { const auto next = (i+1)%3; valid = face(low[i],low[next],high[next]) && face(low[i],high[next],high[i]); }
		if (!valid) { // A piece of cut ground without area has no placement surface either.
			mesh.positions.resize(before); mesh.normals.resize(before); mesh.uv0.resize(before); mesh.colours.resize(before); mesh.company_mask.resize(before); mesh.indices.resize(before);
		}
	}
	if (!mesh.positions.empty()) {
		if (!Scene::ValidateMeshDescriptor(mesh)) return Backend::Error(Backend::ErrorCategory::InvalidData, "invalid preview mesh");
		out.geometry = std::move(mesh);
	}
	return out;
}
Backend::Status AppendConstructionPanel(UiScene &scene, const Content::VoxelPack &pack, const ConstructionPreview &preview, std::span<const TextRun> lines, uint8_t scale, float minimum_top)
{
	const auto invalid = [] { return Backend::Failure(Backend::ErrorCategory::InvalidData, "construction panel stamp/text/layout invalid"); };
	if (!scene.world_hud || (scale != 1 && scale != 2) || !std::isfinite(minimum_top) || minimum_top < 64 || lines.empty() || lines.size() > 3 || lines.size() != preview.lines.size() ||
		scene.stamp.surface_generation != preview.stamp.surface_generation || scene.stamp.scene_revision != preview.stamp.scene_revision || scene.stamp.world_epoch != preview.stamp.world_epoch ||
		std::any_of(scene.elements.begin(),scene.elements.end(),[](const auto &e) { return e.id == 8200; })) return invalid();
	for (size_t i=0; i<lines.size(); ++i) if (lines[i].text != preview.lines[i]) return invalid();
	const float s = scale, width = std::min(480*s, scene.camera.extent.logical_width-32*s);
	const float height = std::min((16+24*lines.size())*s,scene.camera.extent.logical_height-16*s-minimum_top*s);
	const float row_height = (height-16*s)/lines.size();
	const float y = scene.camera.extent.logical_height-height-16*s;
	if (width <= 0 || y < minimum_top*s || row_height < 8*s) return invalid();
	const UiControl control{8200,"panel",{UiAnchor::TopLeft,16*s,y,width,height,0,8},true,false,false,UiControlKind::Decoration};
	auto built = BuildUiScene(pack,scene.camera.extent,scene.stamp,{&control,1}); if (!built) return built.GetError();
	for (size_t i=0; i<lines.size(); ++i) {
		const auto result = AppendVoxelLabel(built.Value(),lines[i],8201+i,{24*s,y+8*s+row_height*i,width-16*s,row_height},9,14*s);
		if (!result) return result;
	}
	const auto offset = scene.meshes.size();
	for (auto &mesh : built.Value().meshes) scene.meshes.push_back(std::move(mesh));
	for (auto element : built.Value().elements) { element.mesh_index += offset; scene.elements.push_back(std::move(element)); }
	return Backend::Status::Ok();
}
Backend::Status ConstructionOverlay::Clear()
{
	if (!this->object && !this->mesh && !this->material) return Backend::Status::Ok();
	const auto idle = this->backend.Fence()->WaitIdle(); if (!idle) return idle;
	if (this->object) { const auto r=this->backend.Objects()->Destroy(this->object); if (!r) return r; this->object={}; }
	if (this->mesh) { const auto r=this->backend.Meshes()->Destroy(this->mesh); if (!r) return r; this->mesh={}; }
	if (this->material) { const auto r=this->backend.Materials()->Destroy(this->material); if (!r) return r; this->material={}; }
	return Backend::Status::Ok();
}
Backend::Status ConstructionOverlay::Replace(const ConstructionPreview &preview)
{
	if (!preview.stamp.world_epoch || preview.stamp.world_epoch!=preview.intent.epoch ||
		(preview.geometry && !Scene::ValidateMeshDescriptor(*preview.geometry)))
		return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid construction overlay");
	const auto cleared=this->Clear(); if (!cleared || !preview.geometry) return cleared;
	const auto mesh=this->backend.Meshes()->Create(*preview.geometry,false); if (!mesh) return mesh.GetError(); this->mesh=mesh.Value();
	Scene::MaterialDescriptor descriptor; descriptor.mode=Scene::MaterialMode::Emissive; descriptor.double_sided=true; descriptor.cast_shadows=false; descriptor.receive_shadows=false;
	const auto material=this->backend.Materials()->Create(descriptor);
	if (!material) { this->Clear(); return material.GetError(); } this->material=material.Value();
	const auto object=this->backend.Objects()->Create({this->mesh,this->material,{RenderObjectCategory::Effect,UINT32_MAX,preview.intent.epoch},{},Scene::RenderLayer::Effects});
	if (!object) { this->Clear(); return object.GetError(); } this->object=object.Value();
	return Backend::Status::Ok();
}
}
