/* OpenTTD-3D, GNU GPL version 2. */
#include "road_presenter.h"
#include "../coordinate.h"
namespace World3D::Frontend {
bool AppendVoxelCrossings(const Landscape::LandscapeChunkInput &input,const RoadAppearance &art,Landscape::TerrainMesh &mesh)
{
	for(const auto &device:input.Devices()) {
		if(!device.crossing || device.x/16!=input.Key().x || device.y/16!=input.Key().y)continue;
		const auto road=std::ranges::find(input.Foundations(),device.key,&Snapshot::InfrastructureRecord::key);
		const auto ground=std::ranges::find(input.Terrain(),device.key,&Snapshot::TerrainRecord::key);
		if(road==input.Foundations().end() || ground==input.Terrain().end() || ground->tile_class!=Snapshot::TileClass::Road || (road->road_bits!=5 && road->road_bits!=10))return false;
		const bool x=road->road_bits==10;
		const float height=(road->has_foundation?road->surface_base_height:ground->base_height)*World3D::Coordinate::HEIGHT_SCALE;
		const auto box=[&](float a0,float b0,float a1,float b1,float low,float high,std::array<uint8_t,4> colour) {
			for(unsigned c=0;c<3;++c) {const float v=colour[c]/255.f;colour[c]=uint8_t(std::lround(255*(v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f))));}
			const float x0=device.x+(x?a0:b0),x1=device.x+(x?a1:b1),z0=device.y+(x?b0:a0),z1=device.y+(x?b1:a1);
			const std::array<Vec3,8> p{{{x0,height+low,z0},{x0,height+low,z1},{x1,height+low,z1},{x1,height+low,z0},{x0,height+high,z0},{x0,height+high,z1},{x1,height+high,z1},{x1,height+high,z0}}};
			for(const auto face:{std::array<unsigned,4>{4,5,6,7},{3,2,1,0},{0,1,5,4},{1,2,6,5},{2,3,7,6},{3,0,4,7}}) {
				const auto a=p[face[0]],b=p[face[1]],c=p[face[2]];const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z};
				const auto normal=Landscape::PackTerrainNormal({ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x});
				for(const auto tri:{std::array<unsigned,3>{0,1,2},{0,2,3}}) {mesh.faces.push_back({device.key,device.x,device.y,face[0]!=4});for(const auto index:tri) {Landscape::TerrainVertex vertex;vertex.position=p[face[index]];vertex.normal=*normal;vertex.uv={vertex.position.x,vertex.position.z};vertex.tint=colour;mesh.indices.push_back(uint32_t(mesh.vertices.size()));mesh.vertices.push_back(vertex);}}
			}
		};
		// Rail runs perpendicular to the native road axis; no independent topology.
		for(float at:{.40625f,.5625f})box(at,0,at+.03125f,1,.125f,.171875f,art.details[0]);
		for(float along:{.125f,.375f,.625f,.875f})box(.25f,along,.75f,along+.03125f,.125f,.140625f,art.colours[2]);
		for(float along:{.15625f,.8125f}) {
			const float side=along<.5f?.15625f:.78125f;
			box(along,side,along+.03125f,side+.0625f,0,.25f,art.details[1]);
			for(unsigned segment=0;segment<4;++segment) {
				const auto colour=art.details[segment%2?3:4];
				if(device.crossing_barred)box(along,.1875f+segment*.15625f,along+.03125f,.34375f+segment*.15625f,.25f,.28125f,colour);
				else box(along,side,along+.03125f,side+.0625f,.25f+segment*.15625f,.40625f+segment*.15625f,colour);
			}
		}
	}
	return true;
}
}
