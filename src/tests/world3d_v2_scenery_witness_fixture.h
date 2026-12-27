/* OpenTTD-3D, GNU GPL version 2. Shared private W44 scenery witness inputs. */
#ifndef WORLD3D_V2_SCENERY_WITNESS_FIXTURE_H
#define WORLD3D_V2_SCENERY_WITNESS_FIXTURE_H
#include "../world3d/frontend/scenery_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/landscape/landscape_build.h"
#include "../command_func.h"
#include "../landscape_cmd.h"
#include "../core/backup_type.hpp"
#include "../openttd.h"
#include "../company_type.h"
#include "../company_func.h"
#include "../tile_map.h"
#include "../world3d/math/camera_matrices.h"
#include <stdexcept>
namespace World3D::SceneryWitness {
inline void Need(bool okay,const std::string &why) {if(!okay)throw std::runtime_error(why);}
struct Site {RenderObjectKey key;bool tree=false;unsigned kind=0;bool snowy=false;size_t group=0;};
inline std::vector<Site> Select(const Snapshot::WorldSnapshot &root,const Frontend::SceneryAppearance &appearance,const Frontend::VegetationAppearance &tree_art,unsigned climate)
{
		std::vector<Site> sites;const auto models=Frontend::BuildVoxelScenery(root,appearance);Need(bool(models),"native scenery source rejected");uint64_t vertices=0,indices=0;std::array<size_t,5> families{};for(const auto &model:*models){vertices+=model.mesh.positions.size();indices+=model.mesh.indices.size();const auto &rows=*root.chunks->at({model.x/16,model.y/16}).terrain;const auto source=std::ranges::find(rows,model.key,&Snapshot::TerrainRecord::key);Need(source!=rows.end(),"native scenery diagnostic source missing");const auto family=source->tile_class==Snapshot::TileClass::Trees?Snapshot::GroundClass::Rough:source->ground;Need(uint8_t(family)<families.size(),"native scenery diagnostic family invalid");++families[uint8_t(family)];}std::printf("W44-005 phase=select climate=%u snapshotMap=%ux%u nativeMap=%ux%u sceneryModels=%zu vertices=%llu indices=%llu captureEstimateBytes=%llu familiesGrass=%zu rough=%zu rocks=%zu fields=%zu desert=%zu\n",climate,root.width,root.height,Map::SizeX(),Map::SizeY(),models->size(),static_cast<unsigned long long>(vertices),static_cast<unsigned long long>(indices),static_cast<unsigned long long>(vertices*80+indices*4),families[0],families[1],families[2],families[3],families[4]);std::fflush(stdout);std::set<unsigned> kinds;
		for(const auto &m:*models){if(m.x<6 || m.y<6 || m.x+6>=root.width || m.y+6>=root.height)continue;const auto &tiles=*root.chunks->at({m.x/16,m.y/16}).terrain;const auto t=std::ranges::find(tiles,m.key,&Snapshot::TerrainRecord::key);Need(t!=tiles.end(),"native scenery tile missing");if(t->tile_class==Snapshot::TileClass::Clear && kinds.insert(unsigned(t->ground)).second)sites.push_back({m.key,false,unsigned(t->ground)});}
		Need(!sites.empty(),"native climate has no scenery witness");
		const auto *art=&tree_art;std::optional<Site> ordinary,snowy;
		for(const auto &[address,chunk]:*root.chunks){const auto input=Landscape::AssembleLandscapeChunk(std::make_shared<const Snapshot::WorldSnapshot>(root),address);Need(bool(input),"native tree input missing");const auto trees=Frontend::BuildVoxelVegetation(*input,climate,*art);Need(bool(trees),"native tree models rejected");for(const auto &v:*chunk.vegetation)if(v.x/16==address.x && v.y/16==address.y && v.x>=6 && v.y>=6 && v.x+6<root.width && v.y+6<root.height){if(climate==1 && (v.tree_type!=12 || v.growth!=3))continue;const auto t=std::ranges::find(*chunk.terrain,v.key,&Snapshot::TerrainRecord::key);Need(t!=chunk.terrain->end(),"native tree terrain missing");const bool snow=climate==1 && (t->tree_ground==Snapshot::TreeGroundClass::SnowOrDesert || t->tree_ground==Snapshot::TreeGroundClass::RoughSnow) && t->tree_density>=2;size_t group=0;bool found=false;for(size_t slot=0;slot<trees->slots.size();++slot)for(const auto &i:trees->slots[slot])if(i.object_id==v.key){group=slot;found=true;break;}Need(found && (group>=40)==snow,"native snowy source group mismatch");if(snow && !snowy)snowy=Site{v.key,true,0,true,group};if(!snow && !ordinary)ordinary=Site{v.key,true,0,false,group};}if(ordinary && (climate!=1 || snowy))break;}
		Need(bool(ordinary),"native ordinary tree witness missing");sites.push_back(*ordinary);if(climate==1){Need(bool(snowy),"NOT_VERIFIED: Arctic type12 grown snowy ground density>=2 site unavailable");sites.push_back(*snowy);}
	return sites;
}
inline void Isolate(const std::vector<Site> &sites)
{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);std::set<uint32_t> keep;for(const auto &site:sites)keep.insert(site.key.authoritative_id);
		for(const auto &site:sites){const auto tile=TileIndex{site.key.authoritative_id};for(int y=int(TileY(tile))-3;y<=int(TileY(tile))+3;++y)for(int x=int(TileX(tile))-3;x<=int(TileX(tile))+3;++x){const auto t=TileXY(x,y);if(keep.contains(t.base()) || (!IsTileType(t,TileType::House) && !IsTileType(t,TileType::Trees)))continue;Need(Command<Commands::LandscapeClear>::Do({},t).Succeeded(),"scenery isolation query rejected");Need(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,t).Succeeded(),"scenery isolation execute rejected");}}
}
struct SiteBounds {Bounds3 bounds;size_t tree_lod=0;};
// Bounds use the displayed aggregate and the same source tree instance/LOD as the oracle.
inline SiteBounds Bounds(std::shared_ptr<const Snapshot::WorldSnapshot> root,const Site &site,const std::vector<Picking::InspectionProxyView> &views,const Frontend::VegetationAppearance &art,const CameraMatrices &camera)
{
	std::optional<Bounds3> bounds;size_t lod=0;
	const auto point=[&](Vec3 p){if(!bounds)bounds=Bounds3{p,p};else{bounds->min={std::min(bounds->min.x,p.x),std::min(bounds->min.y,p.y),std::min(bounds->min.z,p.z)};bounds->max={std::max(bounds->max.x,p.x),std::max(bounds->max.y,p.y),std::max(bounds->max.z,p.z)};}};
	if(site.tree){
		const auto input=Landscape::AssembleLandscapeChunk(root,{site.key.authoritative_id%root->width/16,site.key.authoritative_id/root->width/16});Need(bool(input),"witness bounds tree input missing");
		const auto trees=Frontend::BuildVoxelVegetation(*input,root->presentation->climate,art);Need(bool(trees),"witness bounds tree models missing");
		const auto core=Landscape::BuildChunkBounds(input->Key(),input->Width(),input->Height())->core;
		const double distance=std::hypot(camera.position.x-(core.x0+core.x1)*.5,camera.position.y,camera.position.z-(core.y0+core.y1)*.5);lod=distance<48?0:distance<96?1:2;
		for(size_t group=0;group<trees->slots.size();++group)for(const auto &instance:trees->slots[group])if(instance.object_id==site.key){
			Need((group>=40)==site.snowy,"witness bounds snowy group changed");const auto &model=*art.models[group/4][lod];const auto &m=instance.transform;
			for(auto index:model.indices){const auto p=model.positions[index];point({m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]});}
		}
	}else for(const auto &view:views)if(view.actor.key==site.key){
		Need(bool(view.actor.geometry),"witness bounds aggregate missing");const auto matrix=Scene::BuildObjectMatrix(view.actor.transform);Need(bool(matrix),"witness bounds transform missing");
		for(auto p:view.actor.geometry->positions){const auto world=Scene::TransformPoint(*matrix,p);Need(bool(world),"witness bounds point invalid");point(*world);}
	}
	Need(bool(bounds),"witness bounds geometry missing");return {*bounds,lod};
}
inline bool SameBounds(Bounds3 a,Bounds3 b){return a.min.x==b.min.x && a.min.y==b.min.y && a.min.z==b.min.z && a.max.x==b.max.x && a.max.y==b.max.y && a.max.z==b.max.z;}
}
#endif
