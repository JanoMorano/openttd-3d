/* OpenTTD-3D, GNU GPL version 2. */
#include "scenery_presenter.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include "../snapshot/content_hash.h"
#include "../landscape/terrain_mesher.h"
#include "../coordinate.h"
namespace World3D::Frontend {
Backend::Result<SceneryAppearance> ReadSceneryAppearance(std::string_view bytes){
	try{
		const auto need=[](bool okay){if(!okay)throw std::invalid_argument("invalid base scenery appearance");};need(bytes.size()<=65536);const auto j=nlohmann::json::parse(bytes);need(j.is_object() && j.size()==8 && j.at("schema_version")==1 && j.at("kind")=="voxel-base-scenery");SceneryAppearance art;
		const auto integer=[&](const auto &v,unsigned max){need(v.is_number_integer() && v>=0 && v<=max);return v.template get<unsigned>();};
		const auto &colours=j.at("colours");need(colours.is_array() && colours.size()==16);for(unsigned i=0;i<16;++i){need(colours[i].is_array() && colours[i].size()==4);for(unsigned c=0;c<4;++c)art.colours[i][c]=integer(colours[i][c],255);need(art.colours[i][3]==255);}
		const auto ids=[&](const char *name,auto &rows,bool reserved=false){const auto &v=j.at(name);need(v.is_array() && v.size()==rows.size());for(size_t i=0;i<rows.size();++i){rows[i]=integer(v[i],65535);need(reserved && i+1==rows.size()?rows[i]==0:rows[i]>0);}};
		ids("fields",art.fields);ids("fences",art.fences,true);ids("rough",art.rough);ids("rocks",art.rocks);
		const auto &tints=j.at("climate_tints");need(tints.is_array() && tints.size()==4);for(unsigned i=0;i<4;++i){need(tints[i].is_array() && tints[i].size()==3);for(unsigned c=0;c<3;++c){need(tints[i][c].is_number());const auto v=tints[i][c].get<float>();need(std::isfinite(v) && v>=0 && v<=1);art.climate_tints[i][c]=v;}}
		return art;
	}catch(const std::exception &e){return Backend::Error(Backend::ErrorCategory::InvalidData,e.what());}
}
std::optional<std::vector<SceneryModel>> BuildVoxelSceneryComponents(const Snapshot::WorldSnapshot &root,const SceneryAppearance &art,const GeometryView &view){
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks || !root.presentation || root.presentation->climate>3)return {};
	std::array<std::array<float,4>,16> colours;for(unsigned i=0;i<16;++i){for(unsigned c=0;c<3;++c){const float v=art.colours[i][c]/255.f;colours[i][c]=(v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f))*art.climate_tints[root.presentation->climate][c];}colours[i][3]=1;}
	std::set<RenderObjectKey> seen;std::vector<SceneryModel> models;
	for(const auto &[address,chunk]:*root.chunks){if(!chunk.terrain)return {};if(view.scenery_chunks && !view.scenery_chunks->contains({address.x,address.y}))continue;for(const auto &t:*chunk.terrain){
		if(t.x/16!=address.x || t.y/16!=address.y)continue;const bool clear=t.tile_class==Snapshot::TileClass::Clear,tree_rough=t.tile_class==Snapshot::TileClass::Trees && t.tree_ground==Snapshot::TreeGroundClass::Rough;if(!clear && !tree_rough)continue;
		if(!t.key.IsValid() || t.key.category!=RenderObjectCategory::Tile || t.x>=root.width || t.y>=root.height || t.key.authoritative_id!=uint64_t(t.y)*root.width+t.x || !seen.insert(t.key).second)return {};
		if(clear && (uint8_t(t.ground)>4 || t.density>3 || t.fence_styles>4095 || (t.ground==Snapshot::GroundClass::Fields?(!t.field_type || t.field_type>9):t.fence_styles!=0)))return {};
		const bool fields=clear && t.ground==Snapshot::GroundClass::Fields,rough=tree_rough || (clear && t.ground==Snapshot::GroundClass::Rough),rocks=clear && t.ground==Snapshot::GroundClass::Rocks;
		if((rough && t.clear_variant>=8) || (rocks && t.clear_variant>=2))return {};
		if((clear && t.snow && !rocks) || (!fields && !rough && !rocks))continue;
		const auto ground=Landscape::BuildTerrain({&t,1},{t.x/16,t.y/16},root.width,root.height);if(!ground || ground->indices.empty())return {};
		const auto quality=root.presentation->voxel_detail;const auto lod=view.Lod(t.x,t.y);const unsigned budget=GeometryBudget(96,quality,lod);
		Snapshot::ContentHasher hash;hash.Add(quality);hash.Add(lod);std::apply([&](const auto &...v){(hash.Add(v),...);},Snapshot::ContentFields(t));hash.Add(root.presentation->climate);SceneryModel model{{t.key,t.x,t.y,{},hash.Value()},{float(t.x),WorldTransform::TileCorner(t.x,t.y,t.base_height,0,0).y,float(t.y)}};auto &mesh=model.aggregate.mesh;
		const auto triangle=[&](Vec3 a,Vec3 b,Vec3 c,unsigned colour){const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);if(length<1e-10f)return;n={n.x/length,n.y/length,n.z/length};auto rgba=colours[colour];if(rocks && t.snow && n.y>.5f)for(unsigned channel=0;channel<3;++channel)rgba[channel]=rgba[channel]*(1-(t.density+1)/4.f)+colours[3][channel]*(t.density+1)/4.f;for(auto p:{a,b,c}){if(mesh.positions.empty())mesh.bounds={p,p};else{mesh.bounds.min={std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};}mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(p);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(rgba);mesh.company_mask.push_back(0);}};
		// Clip to the original surface planes, then extrude a closed volume.
		const auto box=[&](float x0,float y0,float z0,float x1,float y1,float z1,unsigned colour){x0+=t.x;x1+=t.x;z0+=t.y;z1+=t.y;for(size_t face=0;face<ground->indices.size();face+=3){
			// A convex triangle gains at most one vertex per clipping plane: 3 + 4 = 7.
			std::array<std::array<Vec3,7>,2> polygons;size_t current=0,count=3;for(unsigned i=0;i<3;++i)polygons[current][i]=ground->vertices[ground->indices[face+i]].position;
			for(unsigned plane=0;plane<4;++plane){const bool x=plane<2,upper=plane&1;const float border=plane==0?x0:plane==1?x1:plane==2?z0:z1;const auto distance=[&](Vec3 p){const float v=x?p.x:p.z;return upper?border-v:v-border;};const auto &polygon=polygons[current];auto &clipped=polygons[1-current];size_t clipped_count=0;for(size_t i=0;i<count;++i){const auto a=polygon[i],b=polygon[(i+1)%count];const float da=distance(a),db=distance(b);if(da>=0)clipped[clipped_count++]=a;if((da<0 && db>0) || (da>0 && db<0)){const float f=da/(da-db);Vec3 p{a.x+f*(b.x-a.x),a.y+f*(b.y-a.y),a.z+f*(b.z-a.z)};if(x)p.x=border;else p.z=border;clipped[clipped_count++]=p;}}current=1-current;count=clipped_count;}
			const auto &polygon=polygons[current];if(count<3)continue;const auto raised=[](Vec3 p,float height){p.y+=height;return p;};for(size_t i=1;i+1<count;++i){triangle(raised(polygon[0],y1),raised(polygon[i],y1),raised(polygon[i+1],y1),colour);triangle(raised(polygon[i+1],y0),raised(polygon[i],y0),raised(polygon[0],y0),colour);}
			for(size_t i=0;i<count;++i){const auto a=polygon[i],b=polygon[(i+1)%count];const bool boundary=(a.x==x0 && b.x==x0)||(a.x==x1 && b.x==x1)||(a.z==z0 && b.z==z0)||(a.z==z1 && b.z==z1);if(boundary){triangle(raised(a,y0),raised(b,y0),raised(b,y1),colour);triangle(raised(a,y0),raised(b,y1),raised(a,y1),colour);}}
		}};
		if(fields){
			// OpenGFX4259/4278 both use field-78-temperate.png.
			const unsigned stage=std::min<unsigned>(t.field_type-1,7),colour=stage==0?0:stage<4?5:6;
			// Closed continuous crop rows preserve growth height without dozens of touching clumps.
			const unsigned rows=std::clamp(budget/24,1u,4u);for(unsigned row=0;row<rows;++row){const float x=(3+row*26.f/rows)/32.f;box(x,0,2/32.f,x+2/32.f,(stage+1)/64.f,30/32.f,colour);}
			model.parts[0]={0,uint32_t(mesh.indices.size())};
			for(unsigned edge=0;edge<4;++edge){auto &range=model.parts[edge+1];range.first_index=uint32_t(mesh.indices.size());const unsigned style=(t.fence_styles>>(3*edge))&7;if(!style || !art.fences[style-1])continue;
				const auto fence=[&](float start,float end,float bottom,float top,unsigned colour){if(edge==0 || edge==2){const float x=edge==0?0:15/16.f;box(x,bottom,start,x+1/16.f,top,end,colour);}else{const float z=edge==3?0:15/16.f;box(start,bottom,z,end,top,z+1/16.f,colour);}};
				// Keep each edge's style and the gate opening as complete volumes.
				if(style==3){for(float p:{0.f,31/32.f})fence(p,p+1/32.f,0,5/32.f,7);fence(0,1,3/32.f,4/32.f,7);if(budget>=72)fence(0,1,1/32.f,2/32.f,7);}
				else if(style==2){fence(0,3/8.f,0,5/32.f,8);fence(5/8.f,1,0,5/32.f,8);fence(3/8.f,5/8.f,1/32.f,4/32.f,7);}
				else{fence(0,1,0,4/32.f,style==6?2:8);if(style==6){fence(0,.5f,4/32.f,5/32.f,14);fence(.5f,1,4/32.f,5/32.f,15);}else if(style==4 || style==5)fence(0,1,4/32.f,6/32.f,style==4?9:10);else if(budget>=72)fence(0,1,4/32.f,5/32.f,8);}
				range.index_count=uint32_t(mesh.indices.size())-range.first_index;
			}
		}else if(rough){const auto found=std::find(art.rough.begin(),art.rough.end(),art.rough[t.clear_variant]);const unsigned pattern=unsigned(found-art.rough.begin());for(unsigned i=0;i<std::clamp(budget/24,1u,4u);++i){const float x=(3+(i*7+pattern*3)%22)/32.f,z=(3+(i*11+pattern*5)%22)/32.f;box(x,0,z,x+6/32.f,(1+(i+pattern)%3)/32.f,z+5/32.f,1);}}
		else if(rocks){
			// Both pinned OpenGFX rock bases use rocks-temperate.png.
			for(unsigned i=0;i<std::clamp(budget/32,1u,3u);++i){const float x=(3+(i*5)%23)/32.f,z=(4+(i*9)%18)/32.f,h=(3+i%3)/32.f;box(x,0,z,x+7/32.f,h*.5f,z+6/32.f,2);box(x+1/32.f,h*.5f,z+1/32.f,x+6/32.f,h,z+5/32.f,i%2?14:15);}
		}
		if(!fields){model.parts[0]={0,uint32_t(mesh.indices.size())};for(unsigned edge=1;edge<5;++edge)model.parts[edge].first_index=uint32_t(mesh.indices.size());}
		if(!Scene::ValidateMeshDescriptor(mesh))return {};models.push_back(std::move(model));
	}}
	return models;
}
std::optional<SceneryComponentCache::Prepared> SceneryComponentCache::Prepare(const Snapshot::WorldSnapshot &root,const GeometryView &view) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks || !root.presentation || root.presentation->climate>3)return {};
	const auto &prefs=*root.presentation;
	const bool compatible=this->epoch==root.world_epoch && this->width==root.width && this->height==root.height && this->climate==prefs.climate && this->quality==prefs.voxel_detail;
	std::map<Snapshot::ChunkAddress,Entry> next;Prepared prepared;
	for(const auto &[address,chunk]:*root.chunks) {
		if(!chunk.terrain)return {}; // Preserve validation even outside the selection.
		if(view.scenery_chunks && !view.scenery_chunks->contains({address.x,address.y}))continue;
		const auto lod=view.Lod(address.x*16,address.y*16);const auto previous=this->entries.find(address);
		Entry entry;
		if(compatible && previous!=this->entries.end() && previous->second.terrain==chunk.terrain)entry=previous->second;
		else entry.terrain=chunk.terrain;
		if(!entry.models[lod]) {
			Snapshot::WorldSnapshot part;part.world_epoch=root.world_epoch;part.revision=root.revision;part.width=root.width;part.height=root.height;part.presentation=root.presentation;
			part.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{address,chunk}});
			auto models=BuildVoxelSceneryComponents(part,this->appearance,view);if(!models)return {};
			entry.models[lod]=std::make_shared<const std::vector<SceneryModel>>(std::move(*models));
		}
		prepared.emplace(address,entry.models[lod]);next.emplace(address,std::move(entry));
	}
	// Publish atomically and retain only the current selection, including empty chunks.
	this->entries=std::move(next);this->epoch=root.world_epoch;this->width=root.width;this->height=root.height;this->climate=prefs.climate;this->quality=prefs.voxel_detail;return prepared;
}
std::optional<std::vector<FacilityModel>> BuildVoxelScenery(const Snapshot::WorldSnapshot &root,const SceneryAppearance &art,const GeometryView &view){auto components=BuildVoxelSceneryComponents(root,art,view);if(!components)return {};std::vector<FacilityModel> models;models.reserve(components->size());for(auto &component:*components)models.push_back(std::move(component.aggregate));return models;}
}
