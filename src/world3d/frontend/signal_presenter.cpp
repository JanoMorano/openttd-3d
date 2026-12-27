/* OpenTTD-3D, GNU GPL version 2. */
#include "signal_presenter.h"
#include "../coordinate.h"
#include "../landscape/terrain_mesher.h"
#include "../picking/ray_geometry.h"
#include "../../3rdparty/fmt/format.h"
#include <numbers>
namespace World3D::Frontend {
static bool ValidDeviceRoot(const Snapshot::WorldSnapshot &root) {return root.schema_version==Snapshot::SchemaVersion && root.revision && root.world_epoch && root.chunks && root.presentation;}
static std::optional<std::vector<SignalPart>> BuildChunkDevices(const Snapshot::WorldSnapshot &root,const Snapshot::ChunkAddress &address,const Snapshot::ChunkDomains &chunk,const DevicePalette &palette,uint64_t milliseconds,bool &blinking,const Content::CatalogPack *catalog)
{
	std::vector<SignalPart> out;
	// Same positions and signal-bit order as native DrawSignals/DrawSingleSignal.
	constexpr unsigned bits[6][2]={{3,2},{3,2},{3,2},{1,0},{2,3},{0,1}};
	constexpr unsigned positions[6][2]={{8,9},{10,11},{4,5},{6,7},{0,1},{2,3}};
	constexpr unsigned xy[2][12][2]={{{8,5},{14,1},{1,14},{9,11},{1,0},{3,10},{11,4},{14,14},{11,3},{4,13},{3,4},{11,13}},{{14,1},{12,10},{4,6},{1,14},{10,4},{0,1},{14,14},{5,12},{11,13},{4,3},{13,4},{3,11}}};
	const std::array<float,4> post{.2f,.22f,.24f,1},white{.8f,.8f,.72f,1},yellow{.85f,.6f,.03f,1};
	{
		if(!chunk.devices || !chunk.terrain || !chunk.infrastructure)return {};
		for(const auto &device:*chunk.devices) {
			if(device.x/16!=address.x || device.y/16!=address.y || (!device.signal_bits && !device.crossing && !device.reservations))continue;
			const auto tile=std::ranges::find(*chunk.terrain,device.key,&Snapshot::TerrainRecord::key);
			const auto rail=std::ranges::find(*chunk.infrastructure,device.key,&Snapshot::InfrastructureRecord::key);
			if(!device.key.IsValid() || tile==chunk.terrain->end() || rail==chunk.infrastructure->end() || device.signal_bits>15 || device.reservations>63)return {};
			const auto surface=Landscape::BuildTerrain({&*tile,1},{address.x,address.y},root.width,root.height,{&*rail,1});if(!surface)return {};
			const auto height=[&](float x,float z){float h=-INFINITY;
				for(size_t face=0;face<surface->faces.size();++face)if(!surface->faces[face].wall) {
				const auto hit=Picking::RayTriangle({{device.x+x,World3D::Coordinate::MAX_WORLD_HEIGHT,device.y+z},{0,-1,0}},surface->vertices[surface->indices[face*3]].position,surface->vertices[surface->indices[face*3+1]].position,surface->vertices[surface->indices[face*3+2]].position);if(hit)h=std::max(h,hit->point.y);
				}
				return h;
			};
			const auto company=std::ranges::find(root.presentation->companies,device.owner,&Snapshot::CompanyColours::id);
			const auto owner=company!=root.presentation->companies.end() && company->colour<palette.size()?palette[company->colour]:white;
			const auto box=[&](uint16_t slot,float x,float y,float z,float w,float h,float d,std::array<float,4> colour,float angle=0.f){
				const float c=std::cos(angle),s=std::sin(angle);Scene::InstanceDescriptor instance;
				instance.object_id=device.key;instance.colour=colour;instance.transform={c*w,0,s*d,device.x+x,0,h,0,y,-s*w,0,c*d,device.y+z};out.push_back({device.key,slot,instance});
			};
			for(unsigned track=0;track<6;++track)if(rail->rail_bits&(1<<track))for(unsigned direction=0;direction<2;++direction)if(device.signal_bits&(1<<bits[track][direction])) {
				const unsigned type=(device.signal_types>>(3*track))&7;if(type>=6)return {};
				const bool semaphore=device.signal_variants&(1<<track),green=device.signal_states&(1<<bits[track][direction]);
				const unsigned p=positions[track][direction],side=root.presentation->signals_right;
				const float x=xy[side][p][0]/16.f,z=xy[side][p][1]/16.f,ground=height(x,z);
				// Native GetSafeSlopeZ anchors corner-track heads to their half;
				// extend the solid post to the actual ground instead of floating it.
				const std::array<std::array<float,2>,4> safe{{{0,0},{15.f/16,15.f/16},{15.f/16,0},{0,15.f/16}}};
				const float h=track<2?ground:height(safe[track-2][0],safe[track-2][1]);if(!std::isfinite(h) || !std::isfinite(ground))return {};
				const uint16_t slot=track*32+direction*16;
				if(catalog) {
					const auto *model=catalog->State(fmt::format("signal-{}-{}/{}",type,semaphore?1:0,green?1:0));if(!model)return {};
					// The catalog shows position 8 of right-hand traffic, turned by 90 degrees.
					const float turn=(std::array<float,6>{0,-90,-135,-135,-45,-45}[track]+direction*180)*std::numbers::pi_v<float>/180,c=std::cos(turn),s=std::sin(turn),ax=11.f/16,az=13.f/16;
					Scene::InstanceDescriptor instance;instance.object_id=device.key;instance.transform={c,0,s,device.x+x-c*ax-s*az,0,1,0,h,-s,0,c,device.y+z+s*ax-c*az};out.push_back({device.key,slot,instance,model});
					continue;
				}
				const float angle=(std::array<float,6>{90,0,-45,-45,45,45}[track]+direction*180)*std::numbers::pi_v<float>/180;
				box(slot,x,ground,z,.03125f,.5625f+h-ground,.03125f,post);
				box(slot+1,x-.03125f,h+.46875f,z-.03125f,.09375f,.1875f,.09375f,post,angle);
				box(slot+2,x,h+.5625f,z+.0625f,.0625f,.0625f,.03125f,green?std::array<float,4>{.025f,.8f,.04f,1}:std::array<float,4>{.85f,.025f,.015f,1},angle);
				constexpr float widths[6]={.0625f,.1875f,.03125f,.0625f,.125f,.125f},heights[6]={.03125f,.03125f,.1875f,.1875f,.0625f,.125f};
				box(slot+3,x,h+.3125f,z,widths[type],heights[type],.03125f,type==1 || type==3?yellow:white,angle);
				box(slot+5,x,h+.21875f,z,.0625f,.0625f,.0625f,owner);
				if(semaphore) {
					const float arm=green?-.785398163f:0,c=std::cos(arm),s=std::sin(arm);
					box(slot+4,x,h+.6875f,z,.25f,.03125f,.03125f,white,angle);
					auto &m=out.back().instance.transform;m[0]*=c;m[8]*=c;m[4]=s*.25f;m[1]=-std::cos(angle)*s*.03125f;m[5]=c*.03125f;m[9]=std::sin(angle)*s*.03125f;
				}
			}
			if(device.crossing && !catalog)for(unsigned side=0;side<2;++side) {
				blinking|=device.crossing_barred;
				const float a=side?.8125f:.15625f,b=side?.78125f:.15625f,x=rail->road_bits==10?a:b,z=rail->road_bits==10?b:a;
				const bool lit=device.crossing_barred && ((milliseconds/500+side)%2==0);const float h=height(x,z);if(!std::isfinite(h))return {};
				box(200+side,x,h+.1875f,z,.0625f,.0625f,.0625f,lit?std::array<float,4>{.85f,.025f,.015f,1}:post);
			}
			if(root.presentation->show_reservations)for(unsigned track=0;track<6;++track)if(device.reservations&(1<<track))for(unsigned i=0;i<8;++i) {
				const float t=(i+.5f)/8;
				const std::array<std::array<float,2>,6> points{{{t,.5f},{.5f,t},{t*.5f,.5f-t*.5f},{.5f+t*.5f,1-t*.5f},{.5f+t*.5f,t*.5f},{t*.5f,.5f+t*.5f}}};
				const auto [x,z]=points[track];const float h=height(x,z);if(!std::isfinite(h))return {};
				box(256+track*8+i,x,h+(catalog?rail->rail_type==2?.058f:rail->rail_type==3?.052f:.044f:rail->rail_type==2?.265625f:.1875f),z,.03125f,.015625f,.03125f,{.08f,.4f,.85f,1});
			}
		}
	}return out;
}
static std::optional<std::vector<SignalPart>> BuildVoxelDevices(const Snapshot::WorldSnapshot &root,const DevicePalette &palette,uint64_t milliseconds,bool &blinking,const Content::CatalogPack *catalog)
{
	if(!ValidDeviceRoot(root))return {};
	std::vector<SignalPart> out;
	for(const auto &[address,chunk]:*root.chunks){const auto parts=BuildChunkDevices(root,address,chunk,palette,milliseconds,blinking,catalog);if(!parts)return {};out.insert(out.end(),parts->begin(),parts->end());}
	return out;
}
std::optional<std::vector<SignalPart>> BuildVoxelDevices(const Snapshot::WorldSnapshot &root,const DevicePalette &palette,uint64_t milliseconds,const Content::CatalogPack *catalog)
{
	bool blinking=false;return BuildVoxelDevices(root,palette,milliseconds,blinking,catalog);
}
namespace {
Scene::MeshDescriptor DeviceCube()
{
	Scene::MeshDescriptor mesh;mesh.bounds={{0,0,0},{1,1,1}};
	const std::array<Vec3,8> corners{{{0,0,0},{0,0,1},{1,0,1},{1,0,0},{0,1,0},{0,1,1},{1,1,1},{1,1,0}}};
	for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}) {
		const auto a=corners[face[0]],b=corners[face[1]],c=corners[face[2]];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z},n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
		for(const auto triangle:{std::array<unsigned,3>{0,1,2},{0,2,3}})for(auto index:triangle){mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(corners[face[index]]);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back({1,1,1,1});mesh.company_mask.push_back(0);}
	}return mesh;
}
}
Backend::Status SignalPresenter::Update(const Snapshot::WorldSnapshot &root,const DevicePalette &palette,uint64_t milliseconds)
{
	using namespace Backend;
	const auto admitted=this->thread.Admit("update signal devices");if(!admitted)return admitted;
	if(this->backend.State()!=LifecycleState::Ready)return Failure(ErrorCategory::Internal,"signal devices require Ready backend");
	if(this->epoch==root.world_epoch && root.revision<this->revision)return Failure(ErrorCategory::InvalidData,"stale device snapshot");
	const bool phase=(milliseconds/500)%2;
	if(this->chunks && root.schema_version==Snapshot::SchemaVersion && this->chunks==root.chunks && this->presentation==root.presentation && this->epoch==root.world_epoch && this->revision==root.revision && this->width==root.width && this->height==root.height && this->palette==palette && (!this->blinking || this->blink_phase==phase)) {
		// Resize invalidates the presenter's retained instance handles as a group.
		if(!this->handles.empty()){const auto info=this->backend.Instances()->Info(this->handles.begin()->second.handle);if(!info)return info.GetError();}
		return Status::Ok();
	}
	const bool keep=this->catalog && ValidDeviceRoot(root) && this->chunks && this->presentation && this->epoch==root.world_epoch && this->width==root.width && this->height==root.height && this->palette==palette &&
		(this->presentation==root.presentation || *this->presentation==*root.presentation) && (this->handles.empty() || this->backend.Instances()->Info(this->handles.begin()->second.handle));
	this->chunks.reset();this->presentation.reset();
	if(!keep)this->built.clear();
	bool blinking=false;++this->builds;std::optional<std::vector<SignalPart>> next;std::set<uint64_t> still;
	if(this->catalog && ValidDeviceRoot(root)) {
		std::erase_if(this->built,[&](const auto &entry){return !root.chunks->contains(entry.first);});
		next.emplace();
		for(const auto &[address,chunk]:*root.chunks) {
			auto &entry=this->built[address];
			const bool same=entry.shown && !entry.blinking && entry.terrain==chunk.terrain && entry.infrastructure==chunk.infrastructure && entry.devices==chunk.devices;
			if(!same) {
				bool blinks=false;auto parts=BuildChunkDevices(root,address,chunk,palette,milliseconds,blinks,this->catalog->pack.get());if(!parts){next.reset();break;}
				entry={chunk.terrain,chunk.infrastructure,chunk.devices,std::move(*parts),blinks,false};blinking|=blinks;
			} else still.insert(uint64_t(address.y)<<32|address.x);
			next->insert(next->end(),entry.parts.begin(),entry.parts.end());
		}
	} else next=BuildVoxelDevices(root,palette,milliseconds,blinking,nullptr);
	if(!next)return Failure(ErrorCategory::InvalidData,"invalid device snapshot");
	if(this->epoch && this->epoch!=root.world_epoch){auto fresh=std::move(this->built);const auto cleared=this->Clear();if(!cleared)return cleared;this->built=std::move(fresh);}
	if(!next->empty() && !this->mesh) {
		this->geometry=DeviceCube();const auto mesh=this->backend.Meshes()->Create(this->geometry,false);if(!mesh)return mesh.GetError();this->mesh=mesh.Value();
		Scene::MaterialDescriptor descriptor;descriptor.roughness=1;const auto material=this->backend.Materials()->Create(descriptor);if(!material)return material.GetError();this->material=material.Value();
	}
	std::set<std::pair<RenderObjectKey,uint16_t>> live;
	for(const auto &part:*next) {
		const auto id=std::pair{part.key,part.slot};live.insert(id);auto old=this->handles.find(id);
		if(old!=this->handles.end() && still.contains(uint64_t(part.key.authoritative_id/root.width/16)<<32|(part.key.authoritative_id%root.width/16)))continue; // Shown already.
		if(old!=this->handles.end() && old->second.model!=part.model){const auto removed=this->backend.Instances()->Destroy(old->second.handle);if(!removed)return removed;this->handles.erase(old);old=this->handles.end();}
		auto mesh=this->mesh;
		if(part.model) {
			auto &shared=this->models[part.model];
			if(!shared){const auto created=this->backend.Meshes()->Create(CatalogDescriptor(part.model->body),false);if(!created)return created.GetError();shared=created.Value();}
			if(!this->picture){const auto created=this->backend.Materials()->Create(this->catalog->materials[0]);if(!created)return created.GetError();this->picture=created.Value();}
			mesh=shared;
		}
		if(old==this->handles.end()) {
			const auto created=this->backend.Instances()->Create({mesh,part.model?this->picture:this->material,Scene::RenderLayer::Infrastructure},{&part.instance,1});if(!created)return created.GetError();this->handles.emplace(id,Shown{created.Value(),part.model});
		} else {
			const auto info=this->backend.Instances()->Info(old->second.handle);if(!info)return info.GetError();const auto &prior=info.Value().instances.front();
			if(prior.transform!=part.instance.transform || prior.colour!=part.instance.colour || prior.company_colour!=part.instance.company_colour){const auto updated=this->backend.Instances()->Update(old->second.handle,{&part.instance,1});if(!updated)return updated;}
		}
	}
	for(auto it=this->handles.begin();it!=this->handles.end();)if(!live.contains(it->first)){const auto removed=this->backend.Instances()->Destroy(it->second.handle);if(!removed)return removed;it=this->handles.erase(it);}else ++it;
	for(auto &[address,entry]:this->built)entry.shown=true;
	this->parts=std::move(*next);this->epoch=root.world_epoch;this->revision=root.revision;
	this->chunks=root.chunks;this->presentation=root.presentation;this->width=root.width;this->height=root.height;this->palette=palette;this->blinking=blinking;this->blink_phase=phase;return Status::Ok();
}
Backend::Status SignalPresenter::Clear()
{
	const auto admitted=this->thread.Admit("clear signal devices");if(!admitted)return admitted;
	this->chunks.reset();this->presentation.reset();
	while(!this->handles.empty()){const auto it=this->handles.begin();const auto removed=this->backend.Instances()->Destroy(it->second.handle);if(!removed)return removed;this->handles.erase(it);}
	this->parts.clear();this->built.clear();this->epoch=this->revision=0;
	if(this->picture){const auto removed=this->backend.Materials()->Destroy(this->picture);if(!removed)return removed;this->picture={};}
	while(!this->models.empty()){const auto it=this->models.begin();if(it->second){const auto removed=this->backend.Meshes()->Destroy(it->second);if(!removed)return removed;}this->models.erase(it);}
	if(this->material){const auto removed=this->backend.Materials()->Destroy(this->material);if(!removed)return removed;this->material={};}
	if(this->mesh){const auto removed=this->backend.Meshes()->Destroy(this->mesh);if(!removed)return removed;this->mesh={};}
	this->geometry={};return Backend::Status::Ok();
}
}
