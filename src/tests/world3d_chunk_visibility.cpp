/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/chunk_visibility.h"
#include "../map_type.h"
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
CameraMatrices NarrowOrtho()
{
	CameraMatrices c; c.position={24,8,24}; c.view_projection.values={.25f,0,0,0,0,0,.25f,0,0,.25f,0,0,-6,-6,.5f,1}; return c;
}
}
TEST_CASE("W09-002 orthographic clipping margin height and distance tie order are literal")
{
	static_assert(MaximumMapTiles==MAX_MAP_SIZE);
	auto camera=NarrowOrtho(); const auto selected=SelectVisibleChunks(camera,ClipDepth::ZeroToOne,128,128,0,1); REQUIRE(selected);
	const std::vector<ChunkKey> expected{{1,1},{0,1},{1,0},{1,2},{2,1},{0,0},{0,2},{2,0},{2,2}};
	REQUIRE(selected->size()==expected.size());
	const auto maximum_map=SelectVisibleChunks(camera,ClipDepth::ZeroToOne,MaximumMapTiles,MaximumMapTiles,0,1); REQUIRE(maximum_map); CHECK(*maximum_map==*selected);
	for (size_t i=0;i<expected.size();++i) { CHECK((*selected)[i].key==expected[i]); CHECK((*selected)[i].in_frustum==(i==0)); if (i) CHECK((*selected)[i-1].distance_squared<=(*selected)[i].distance_squared); }
	// The narrow frustum crosses chunk1,1 although all eight box corners lie outside it.
	const auto empty=SelectVisibleChunks(camera,ClipDepth::ZeroToOne,128,128,3,4); REQUIRE(empty); CHECK(empty->empty());
	camera.view_projection.values[6]=.5f; camera.view_projection.values[14]=0;
	const auto gl=SelectVisibleChunks(camera,ClipDepth::MinusOneToOne,128,128,0,1); REQUIRE(gl); CHECK(*gl==*selected);
	CHECK_FALSE(SelectVisibleChunks(camera,static_cast<ClipDepth>(255),128,128,0,1)); CHECK_FALSE(SelectVisibleChunks(camera,ClipDepth::MinusOneToOne,0,128,0,1)); CHECK_FALSE(SelectVisibleChunks(camera,ClipDepth::MinusOneToOne,4097,128,0,1)); CHECK_FALSE(SelectVisibleChunks(camera,ClipDepth::MinusOneToOne,128,128,2,1));
	camera.view_projection.values[0]=NAN; CHECK_FALSE(SelectVisibleChunks(camera,ClipDepth::ZeroToOne,128,128,0,1));
	camera.view_projection={}; CHECK_FALSE(SelectVisibleChunks(camera,ClipDepth::ZeroToOne,128,128,0,1));
}
TEST_CASE("W09-002 strategy cameras never omit projected visible samples or escape map bounds")
{
	const CameraDomain domain{{{0,0,0},{128,10,128}},16.f/9};
	for (float yaw:{0.f,90.f,180.f,270.f}) for (float pitch:{20.f,55.f,85.f}) for (float aspect:{1.f,16.f/9}) {
		auto d=domain; d.aspect=aspect; auto state=InitialCameraState(d); REQUIRE(state); state->yaw=yaw; state->pitch=pitch; state->target={64,2,64};
		const auto camera=BuildCameraMatrices(*state,d); REQUIRE(camera); const auto selected=SelectVisibleChunks(*camera,ClipDepth::ZeroToOne,128,128,0,10); REQUIRE(selected);
		std::set<ChunkKey> all,visible;
		for (const auto &entry:*selected) { CHECK(entry.key.x<8); CHECK(entry.key.y<8); CHECK(all.insert(entry.key).second); if (entry.in_frustum) visible.insert(entry.key); }
		for (const auto &entry:*selected) { bool within_margin=false; for (const auto &v:visible) if (std::abs(int(entry.key.x)-int(v.x))<=1 && std::abs(int(entry.key.y)-int(v.y))<=1) within_margin=true; CHECK(within_margin); }
		size_t visible_samples=0;
		for (int z=0;z<=128;z+=4) for (int x=0;x<=128;x+=4) for (float y:{0.f,5.f,10.f}) {
			const double point[]{double(x),y,double(z),1}; double clip[4]{}; const auto &m=camera->view_projection.values;
			for (int row=0;row<4;++row) for (int col=0;col<4;++col) clip[row]+=m[col*4+row]*point[col];
			if (clip[3]>0 && std::abs(clip[0])<=clip[3] && std::abs(clip[1])<=clip[3] && clip[2]>=0 && clip[2]<=clip[3]) { ++visible_samples; CHECK(visible.contains(ChunkKey{uint32_t(std::min(x,127)/16),uint32_t(std::min(z,127)/16)})); }
		}
		CHECK(visible_samples>0);
	}
}
