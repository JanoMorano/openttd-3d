/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file vehicle_presenter.cpp Placement of approved vehicle models. */
#include "vehicle_presenter.h"
#include "catalog_infrastructure.h"
#include "catalog_presenter.h"
#include "effect_volume.h"
#include "../../3rdparty/fmt/format.h"
#include "../coordinate.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
namespace World3D::Frontend {
namespace {
constexpr float HALF_TILE=.495f; ///< Room of a wagon along its train, with a hair of space between two of them.
/** Top of the rails or of the road under the wheels, by engine of the base set. */
float WheelHeight(const Snapshot::VehicleRecord &v) {
	if(v.kind==Snapshot::VehicleClass::Road)return .016f;
	if(v.kind!=Snapshot::VehicleClass::Train)return 0;
	return v.engine_type<54?.042f:v.engine_type<84?.056f:.05f;
}
/** Height above the ground of the roof of a locomotive, which no wagon of the same kind of rail exceeds; nothing for the engines themselves. */
float WagonRoof(uint16_t engine) {
	if(engine<54)return engine<27?0:.355f;
	if(engine<84)return engine<57?0:.412f;
	return engine<89?0:.406f;
}
/** The flat pictures draw a locomotive narrower than its track and smaller than a bus. The game fixes the
 * length of a wagon at half a tile, so wagons only fill it and grow across and up: a real locomotive
 * is 1.55 times as high as it is wide, half as high again as a bus and a fifth wider. Pantographs of the electric engines touch the wire, everything else passes under it.
 * An engine at an end of its train has room there and is drawn longer than the game makes it. */
Vec3 VehicleScale(const Snapshot::VehicleRecord &v,const Content::CatalogModel &model) {
	if(v.kind==Snapshot::VehicleClass::Train) {
		constexpr float LONGER=1.3f,ACROSS=1.35f,UP=1.9f,UNDER_WIRE=.02f;
		const auto &b=model.body.bounds;const float along=HALF_TILE/(b.max.x-b.min.x)*(v.free_end!=0?LONGER:1);
		const float reach=(WIRE_HEIGHT-WheelHeight(v))/model.body.bounds.max.y;
		if(v.engine_type>=23 && v.engine_type<=26)return {along,reach,ACROSS};
		if(const float roof=WagonRoof(v.engine_type);roof>0)return {along,std::min(UP,(roof-WheelHeight(v))/b.max.y),ACROSS};
		return {along,std::min(UP,reach-UNDER_WIRE/model.body.bounds.max.y),ACROSS};
	}
	if(v.kind==Snapshot::VehicleClass::Road)return {.9f,.9f,.9f};
	return {1,1,1};
}
/** How far a longer engine moves towards its free end, so that the coupled end stays where a wagon would have it. */
float VehicleShift(const Snapshot::VehicleRecord &v,const Content::CatalogModel &model,float along) {
	if(v.kind!=Snapshot::VehicleClass::Train || v.free_end==0)return 0;
	const auto &b=model.body.bounds;const float longer=along-HALF_TILE/(b.max.x-b.min.x);
	return longer*(v.free_end>0?.5f-b.min.x:.5f-b.max.x);
}
/** Model of the bulldozer and the bubble; everything else is a volume. */
const Content::CatalogModel *EffectModel(const Snapshot::EffectRecord &e,const Content::CatalogPack &pack) {
	constexpr std::array<uint16_t,12> first{3701,3079,3073,3084,2040,3709,3737,3725,1416,4748,2040,2040};
	const unsigned kind=unsigned(e.kind);if(kind>=first.size() || e.picture<first[kind])return nullptr;
	unsigned frame=e.picture-first[kind];
	if(kind==8)frame=0; // One bulldozer, turned below.
	else if(kind==9) { // Catalog order: appearing, rising, bursting, absorbed.
		if(frame<3)frame+=3;else if(frame<6)frame-=3;else if(frame==6)frame=3;else --frame;
	}
	else return nullptr;
	return pack.State(fmt::format("effect-{}/{}",kind,frame));
}
}
std::optional<std::vector<VehicleModel>> BuildCatalogVehicles(const Snapshot::WorldSnapshot &root,const Content::CatalogPack &pack) {
	std::vector<VehicleModel> out;if(!root.vehicles || !root.chunks)return {};
	const auto state=root.presentation?*root.presentation:Snapshot::PresentationState{};
	constexpr uint8_t HIDDEN=1; // VehState::Hidden: in a depot or a tunnel.
	const auto ground=[&](uint32_t x,uint32_t y,float otherwise) {
		const auto chunk=root.chunks->find({x/16,y/16});if(chunk==root.chunks->end() || !chunk->second.terrain)return otherwise;
		for(const auto &t:*chunk->second.terrain)if(t.x==x && t.y==y){float height=0;for(uint8_t c=0;c<4;++c)height=std::max(height,WorldTransform::TileCorner(x,y,t.base_height,t.slope,c).y);return height;}
		return otherwise;
	};
	/** Turns about the vertical axis in eighths; models keep their middle at 0.5,0.5 of a tile. */
	const auto place=[&](VehicleModel &model,const Snapshot::SourcePosition &position,int eighths,float pitch,Vec3 scale,float shift=0)->bool {
		auto &at=model.transform;at.scale=scale;at.translation=WorldTransform::FromOpenTTD({float(position.x),float(position.y),float(position.z)});
		const auto tile=WorldTransform::TileAt(at.translation);if(!tile || tile->x<0 || tile->y<0 || uint32_t(tile->x)>=root.width || uint32_t(tile->y)>=root.height)return false;
		model.x=uint32_t(tile->x);model.y=uint32_t(tile->y);
		const float half=eighths*std::numbers::pi_v<float>/8,c=std::cos(half),s=std::sin(half),pc=std::cos(pitch/2),ps=std::sin(pitch/2);
		at.rotation={s*ps,s*pc,c*ps,c*pc}; // First the pitch about Z, then the turn about Y.
		const float cy=std::cos(2*half),sy=std::sin(2*half),cp=std::cos(pitch),sp=std::sin(pitch);
		const float along=.5f*scale.x-shift,across=.5f*scale.z;
		at.translation.x-=along*cy*cp+across*sy;at.translation.y-=along*sp;at.translation.z-=across*cy-along*sy*cp;
		return true;
	};
	for(const auto &v:*root.vehicles) {
		if(v.status&HIDDEN)continue;
		if(!v.key.IsValid() || v.key.category!=RenderObjectCategory::Vehicle)return {};
		VehicleModel model;model.key=v.key;
		// The nose of a model points along +X, which is the game's south-west.
		constexpr std::array<int,8> quarter{3,4,5,6,7,0,1,2}; // N,NE,E,SE,S,SW,W,NW as eighths of a turn about Y.
		const bool aircraft=v.kind==Snapshot::VehicleClass::Aircraft,shadow=aircraft && v.subtype==4,rotor=aircraft && v.subtype==6;
		if(uint8_t(v.direction)>7 && !shadow && !rotor)return {}; // The game gives shadows and rotors no direction.
		int turn=quarter[uint8_t(v.direction)&7];float pitch=0,lift=WheelHeight(v);
		constexpr uint16_t ROTOR=3902,BLIMP=3905;
		if(shadow)continue; // Only disasters have a shadow model.
		if(v.kind==Snapshot::VehicleClass::Disaster) {
			unsigned frame=v.subtype==0 && v.picture!=BLIMP?v.picture==BLIMP+1?1:2:v.subtype==2 && v.picture==3909?1:v.subtype==8 && v.picture>=ROTOR?std::min(v.picture-ROTOR,2):0;
			model.model=pack.State(fmt::format("disaster-{}/{}",v.subtype,frame));model.clickable=false;
			turn=v.subtype>=13?turn-4:0; // Only submarines have a picture for each direction; the model shows north-east.
		} else if(rotor) {
			model.model=pack.State(fmt::format("disaster-8/{}",v.picture>=ROTOR?std::min(v.picture-ROTOR,2):0));model.clickable=false;turn=0;
		} else {
			model.model=pack.State(fmt::format("engine-{}/{}/{}",v.engine_type,state.climate,v.loaded?1:0));
			if(v.reversed)turn+=4;
			pitch=float(v.reversed?-v.incline:v.incline)*std::atan(Coordinate::HEIGHT_SCALE); // One height level over one tile.
			model.palette=CatalogCompanyPalette(state,v.owner);
		}
		if(!model.model)continue;
		const Vec3 scale=VehicleScale(v,*model.model);
		if(!place(model,v.position,turn,pitch,scale,VehicleShift(v,*model.model,scale.x)))continue;
		auto &y=model.transform.translation.y;y+=lift;
		if(aircraft || (v.kind==Snapshot::VehicleClass::Disaster && v.subtype<13)) {
			constexpr float ROTOR_OFFSET=5.f/8*Coordinate::HEIGHT_SCALE,MAST=.235f; // The rotor sits on the mast, not at its offset in the flat picture.
			const bool blades=rotor || (!aircraft && v.subtype==8);
			const float floor=ground(model.x,model.y,y),altitude=std::max(0.f,y-(blades?ROTOR_OFFSET:0)-floor);
			y=floor+altitude+(blades?MAST:0);
		}
		out.push_back(model);
	}
	if(root.effects)for(const auto &e:*root.effects) {
		if(e.status&HIDDEN)continue;
		VehicleModel model;model.key=e.key;model.clickable=false;
		if(const auto volume=BuildEffectVolume(e,pack.white);volume && e.key.IsValid()) {
			auto at=WorldTransform::FromOpenTTD({float(e.position.x),float(e.position.y),float(e.position.z)});const auto tile=WorldTransform::TileAt(at);
			if(!tile || tile->x<0 || tile->y<0 || uint32_t(tile->x)>=root.width || uint32_t(tile->y)>=root.height)continue;
			model.x=uint32_t(tile->x);model.y=uint32_t(tile->y);at={at.x+volume->shift.x,at.y+volume->shift.y,at.z+volume->shift.z};
			model.volume=volume->mesh;model.transform.translation=at;model.transform.rotation={0,std::sin(volume->turn/2),0,std::cos(volume->turn/2)};out.push_back(std::move(model));continue;
		}
		model.model=EffectModel(e,pack);
		const int turn=e.kind==Snapshot::EffectClass::Bulldozer && e.picture>=1416 && e.picture<1420?2*(e.picture-1416):0;
		if(!e.key.IsValid() || !model.model || !place(model,e.position,turn,0,{1,1,1}))continue;
		out.push_back(model);
	}
	return out;
}
}
