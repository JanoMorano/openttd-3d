/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_ground.cpp Choice and projection of catalog ground pictures. */
#include "catalog_ground.h"
#include "../../3rdparty/fmt/format.h"
#include "../coordinate.h"
#include <algorithm>
#include <cmath>
namespace World3D::Frontend {
namespace {
/** How dark the drawn temperate slopes are against flat grass, by the side they face; brighter ones cannot exceed the picture. */
uint8_t Shade(const Content::CatalogMesh &picture,const std::array<Vec3,3> &p) {
	if(std::ranges::any_of(picture.vertices,[](const auto &v){return v.position.y!=0;}))return 255;
	const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z};
	const float up=u.z*v.x-u.x*v.z;if(!up)return 255;
	const auto side=[](float slope){return slope>.1f?1:slope<-.1f?-1:0;};const int x=side((u.y*v.z-u.z*v.y)/up),z=side((u.x*v.y-u.y*v.x)/up);
	return z<0?(x>0?166:x<0?219:173):x>0 && z==0?186:255;
}
struct Corner { Vec3 position; std::array<float,2> uv; };
/** Cut a triangle of terrain along the halves of its picture; every piece lies on one drawn half, never on the padding beside it. */
std::vector<std::array<Corner,3>> Project(const Content::CatalogMesh &picture,const std::array<Vec3,3> &points,float tile_x,float tile_y) {
	const auto weights=[&](size_t face,Vec3 p) {
		const auto a=picture.vertices[picture.indices[face]].position,b=picture.vertices[picture.indices[face+1]].position,c=picture.vertices[picture.indices[face+2]].position;
		const float x=p.x-tile_x,z=p.z-tile_y,d=(b.z-c.z)*(a.x-c.x)+(c.x-b.x)*(a.z-c.z);std::array<float,3> w{-1,-1,-1};if(!d)return w;
		w[0]=((b.z-c.z)*(x-c.x)+(c.x-b.x)*(z-c.z))/d;w[1]=((c.z-a.z)*(x-c.x)+(a.x-c.x)*(z-c.z))/d;w[2]=1-w[0]-w[1];return w;
	};
	const auto area=[](Vec3 a,Vec3 b,Vec3 c){return std::abs((b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x));};
	const auto corner=[&](size_t face,Vec3 p) {
		auto w=weights(face,p);float sum=0;for(auto &v:w){v=std::max(v,0.f);sum+=v;}
		Corner out{p,{}};for(size_t c=0;c<3;++c)for(size_t k=0;k<2;++k)out.uv[k]+=sum?w[c]/sum*picture.vertices[picture.indices[face+c]].uv[k]:0;
		for(auto &v:out.uv)v=std::clamp(v,0.f,1.f);
		return out;
	};
	constexpr float EDGE=1e-4f;std::vector<std::array<Corner,3>> out;float covered=0;const float whole=area(points[0],points[1],points[2]);
	for(size_t face=0;face<picture.indices.size();face+=3) {
		std::vector<Vec3> shape(points.begin(),points.end());
		for(size_t side=0;side<3 && !shape.empty();++side) {
			std::vector<Vec3> kept;
			for(size_t i=0;i<shape.size();++i) {
				const Vec3 a=shape[i],b=shape[(i+1)%shape.size()];const float u=weights(face,a)[side],v=weights(face,b)[side];
				if(u>=-EDGE)kept.push_back(a);
				if((u>EDGE && v<-EDGE) || (u<-EDGE && v>EDGE)){const float t=u/(u-v);kept.push_back({a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t});}
			}
			shape=std::move(kept);
		}
		for(size_t i=2;i<shape.size();++i)if(const float size=area(shape[0],shape[i-1],shape[i]);size>EDGE){covered+=size;out.push_back({corner(face,shape[0]),corner(face,shape[i-1]),corner(face,shape[i])});}
	}
	if(covered>=whole*.99f)return out;
	/* A sliver or a point beyond the tile: the half under its middle, held inside the drawing. */
	const Vec3 middle{(points[0].x+points[1].x+points[2].x)/3,0,(points[0].z+points[1].z+points[2].z)/3};size_t best=0;float depth=-INFINITY;
	for(size_t face=0;face<picture.indices.size();face+=3)if(const float d=std::ranges::min(weights(face,middle));d>depth){depth=d;best=face;}
	return {{corner(best,points[0]),corner(best,points[1]),corner(best,points[2])}};
}
}
std::shared_ptr<const CatalogGround> CatalogGround::Of(std::shared_ptr<const Content::CatalogPack> pack) {
	auto out=std::make_shared<CatalogGround>();out->pack=pack;
	const auto picture=[&](const std::string &state)->Picture{const auto *model=pack->State(state);return !model?nullptr:!model->body.Empty()?&model->body:!model->ground.Empty()?&model->ground:nullptr;};
	/** The corners of a picture tell which slope it was drawn for. */
	const auto slopes=[&](const std::string &name,Slopes &to) {
		for(unsigned variant=0;variant<19;++variant)if(const auto shape=picture(fmt::format("{}/{}",name,variant)))for(uint8_t slope=0;slope<32;++slope) {
			if((slope&16) && slope!=23 && slope!=27 && slope!=29 && slope!=30)continue;
			if(!to[slope] && slope!=15 && std::ranges::all_of(shape->vertices,[&](const auto &v) {
				for(uint8_t c=0;c<4;++c){const auto corner=WorldTransform::TileCorner(0,0,0,slope,c);if(corner.x==v.position.x && corner.z==v.position.z)return std::abs(corner.y-v.position.y)<.001f;}
				return false;
			}))to[slope]=shape;
		}
	};
	for(unsigned climate=0;climate<4;++climate){out->bare[climate]=picture(fmt::format("terrain-0-{}/0",climate));out->flat_grass[climate]=picture(fmt::format("terrain-1-{}/0",climate));if(!out->bare[climate] || !out->flat_grass[climate])return nullptr;}
	slopes("terrain-slopes",out->grass);slopes("water-3",out->shore);
	for(size_t i=0;i<out->fields.size();++i)slopes(fmt::format("scenery-field_sprites-{}",i),out->fields[i]);
	for(size_t i=0;i<out->rough.size();++i)slopes(fmt::format("scenery-rough_sprites-{}",i),out->rough[i]);
	for(size_t i=0;i<out->rocks.size();++i)slopes(fmt::format("scenery-rock_sprites-{}",i),out->rocks[i]);
	out->desert=picture("terrain-5-2/0");out->snow=picture("terrain-6-1/0");for(unsigned i=0;i<3;++i)out->water[i]=picture(fmt::format("water-{}/0",i));
	const auto flat=[](const auto &family){return std::ranges::all_of(family,[](const auto &s){return s[0]!=nullptr;});};
	return out->desert && out->snow && out->grass[0] && flat(out->fields) && flat(out->rough) && flat(out->rocks) && std::ranges::all_of(out->water,[](auto p){return p!=nullptr;})?out:nullptr;
}
CatalogGround::Picture CatalogGround::Choose(const Snapshot::TerrainRecord &t,const Snapshot::InfrastructureRecord *f,uint8_t climate) const {
	using Snapshot::GroundClass;using Snapshot::TreeGroundClass;using Snapshot::TileClass;
	const uint8_t slope=(f && f->has_foundation?f->surface_slope:t.slope)&31;
	const auto on=[&](const Slopes &s){return s[slope]?s[slope]:s[0];};
	/* The slopes are drawn in temperate colours only; elsewhere the flat picture of the climate lies on them. */
	const auto grass=[&](unsigned density)->Picture{return density<2?this->bare[climate]:slope && climate==0?on(this->grass):this->flat_grass[climate];};
	const Picture cold=climate==2?this->desert:this->snow;
	if(t.coast && slope && this->shore[slope])return this->shore[slope];
	switch(t.tile_class) {
		case TileClass::Clear:
			if(t.ground==GroundClass::Fields)return t.field_type && t.field_type<=this->fields.size()?on(this->fields[t.field_type-1]):nullptr;
			if(t.ground==GroundClass::Rocks)return on(this->rocks[t.clear_variant%2]);
			if((t.snow || t.ground==GroundClass::Desert) && t.density>=2)return cold;
			if(t.ground==GroundClass::Rough)return slope?on(this->rough[0]):this->rough[t.clear_variant%8][0];
			return t.snow || t.ground==GroundClass::Desert?grass(3):grass(t.density);
		case TileClass::Trees:
			if((t.tree_ground==TreeGroundClass::SnowOrDesert || t.tree_ground==TreeGroundClass::RoughSnow) && t.tree_density>=2)return cold;
			if(t.tree_ground==TreeGroundClass::Rough || t.tree_ground==TreeGroundClass::RoughSnow)return slope?on(this->rough[0]):this->rough[t.clear_variant%8][0];
			return grass(t.tree_ground==TreeGroundClass::Grass?t.tree_density:3);
		case TileClass::Void:case TileClass::Unknown:return nullptr;
		default:return f && f->snow_or_desert?cold:grass(3);
	}
}
std::optional<GrassTerrainParts> CatalogGround::Terrain(const Landscape::LandscapeChunkInput &input,const Landscape::TerrainMesh &mesh,uint8_t climate) const {
	if(climate>3 || mesh.faces.size()*3!=mesh.indices.size())return {};
	std::map<RenderObjectKey,Picture> pictures;std::map<RenderObjectKey,const Snapshot::InfrastructureRecord *> foundations;
	for(const auto &f:input.Foundations())foundations.emplace(f.key,&f);
	for(const auto &t:input.Terrain())if(t.x/16==input.Key().x && t.y/16==input.Key().y){const auto f=foundations.find(t.key);pictures.emplace(t.key,this->Choose(t,f==foundations.end()?nullptr:f->second,climate));}
	GrassTerrainParts out;std::vector<uint32_t> plain(mesh.vertices.size(),UINT32_MAX);
	for(size_t face=0;face<mesh.faces.size();++face) {
		const auto &owner=mesh.faces[face];const auto at=pictures.find(owner.owner);const Picture picture=owner.wall || at==pictures.end()?nullptr:at->second;
		if(!picture) {
			out.plain.faces.push_back(owner);
			for(size_t c=0;c<3;++c){const auto index=mesh.indices[face*3+c];auto &to=plain[index];if(to==UINT32_MAX){to=uint32_t(out.plain.vertices.size());out.plain.vertices.push_back(mesh.vertices[index]);}out.plain.indices.push_back(to);}
			continue;
		}
		std::array<Vec3,3> points;for(size_t c=0;c<3;++c)points[c]=mesh.vertices[mesh.indices[face*3+c]].position;
		const uint8_t shade=Shade(*picture,points);
		for(const auto &piece:Project(*picture,points,float(owner.x),float(owner.y))) {
			out.indexed.faces.push_back(owner);
			for(size_t c=0;c<3;++c){auto v=mesh.vertices[mesh.indices[face*3+c]];v.position=piece[c].position;v.uv=piece[c].uv;v.tint={shade,shade,shade,255};out.indexed.indices.push_back(uint32_t(out.indexed.vertices.size()));out.indexed.vertices.push_back(v);}
		}
	}
	for(const auto &t:input.Terrain())if(const auto f=foundations.find(t.key);t.x/16==input.Key().x && t.y/16==input.Key().y && f!=foundations.end() && f->second->portal.start!=UINT32_MAX && f->second->portal.tunnel && f->second->portal.transport==0) {
		const auto &r=f->second->portal;const auto *tunnel=this->pack->State(fmt::format("tunnel-{}/{}",std::min<unsigned>(r.rail_type,3),r.direction));const Picture picture=pictures.at(t.key);if(!tunnel || !picture)return {};
		const bool drawn=climate==0 && !f->second->snow_or_desert;const float floor=r.height*Coordinate::HEIGHT_SCALE;const auto &hill=tunnel->track;
		for(size_t face=0;face<hill.indices.size();face+=3) {
			std::array<Vec3,3> p;for(size_t c=0;c<3;++c)p[c]=hill.vertices[hill.indices[face+c]].position;
			const Vec3 u{p[1].x-p[0].x,p[1].y-p[0].y,p[1].z-p[0].z},v{p[2].x-p[0].x,p[2].y-p[0].y,p[2].z-p[0].z},n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
			// Drawn in temperate grass only; elsewhere a piece of the tile's own picture lies on every side, darker away from the light.
			const float length=std::hypot(n.x,n.y,n.z);const auto shade=uint8_t(drawn?255:std::lround(255*std::clamp(.8f+.2f*n.y/length+.15f*(n.z-n.x)/length,.5f,1.f)));
			out.indexed.faces.push_back({t.key,t.x,t.y,false});
			for(size_t c=0;c<3;++c) {
				Landscape::TerrainVertex to;to.position={t.x+p[c].x,floor+p[c].y,t.y+p[c].z};to.tint={shade,shade,shade,255};to.uv=hill.vertices[hill.indices[face+c]].uv;
				if(!drawn){const std::array<float,2> w{std::clamp((std::abs(n.x)>std::abs(n.z)?p[c].z:p[c].x)*.5f,0.f,.5f),std::clamp((p[c].y+(n.y>.7f*length?p[c].z:0.f))*.5f,0.f,.5f)};for(size_t k=0;k<2;++k){const auto at=[&](size_t i){return picture->vertices[picture->indices[i]].uv[k];};to.uv[k]=at(0)+w[0]*(at(1)-at(0))+w[1]*(at(2)-at(0));}}
				out.indexed.indices.push_back(uint32_t(out.indexed.vertices.size()));out.indexed.vertices.push_back(to);
			}
		}
	}
	return out;
}
std::optional<Landscape::TerrainMesh> CatalogGround::Water(const Landscape::LandscapeChunkInput &input,const Landscape::TerrainMesh &mesh) const {
	std::map<RenderObjectKey,Snapshot::WaterClass> kinds;for(const auto &t:input.Terrain())kinds.emplace(t.key,t.water);
	Landscape::TerrainMesh out;
	for(size_t face=0;face<mesh.faces.size();++face) {
		const auto &owner=mesh.faces[face];std::array<Vec3,3> points;for(size_t c=0;c<3;++c)points[c]=mesh.vertices[mesh.indices[face*3+c]].position;
		const auto kind=kinds.find(owner.owner);if(kind==kinds.end())return {};
		const unsigned which=kind->second==Snapshot::WaterClass::Canal?1:kind->second==Snapshot::WaterClass::River?2:0;
		std::vector<std::array<Corner,3>> pieces;
		if(owner.wall)pieces.push_back({Corner{points[0],this->pack->white},Corner{points[1],this->pack->white},Corner{points[2],this->pack->white}});
		else pieces=Project(*this->water[which],points,float(owner.x),float(owner.y));
		for(const auto &piece:pieces) {
			out.faces.push_back(owner);
			for(size_t c=0;c<3;++c){auto v=mesh.vertices[mesh.indices[face*3+c]];v.position=piece[c].position;v.uv=piece[c].uv;if(!owner.wall)v.tint={255,255,255,255};out.indices.push_back(uint32_t(out.vertices.size()));out.vertices.push_back(v);}
		}
	}
	return out;
}
}
