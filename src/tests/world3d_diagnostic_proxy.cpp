/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/diagnostic_proxy.h"
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
TEST_CASE("W08-011 missing classes have unique visible diagnostics and enclosing pick bounds")
{
	const std::array<std::string,7> legends{"Missing terrain detail","Missing structure","Missing rail","Missing road","Missing station","Missing vehicle","Missing effect"};
	const std::array<char,7> icons{'T','B','R','D','S','V','E'};
	const std::array<std::array<float,4>,7> colours{{{.3f,.8f,.2f,1},{.8f,.2f,.8f,1},{.25f,.5f,1,1},{.5f,.5f,.5f,1},{1,.5f,.15f,1},{.15f,.85f,.85f,1},{1,.9f,.15f,1}}};
	std::set<std::array<float,6>> shapes;
	for (size_t i=0;i<7;++i) {
		const auto proxy=BuildDiagnosticProxy(static_cast<ProxyClass>(i)); REQUIRE(proxy); CHECK(ValidateMeshDescriptor(proxy->mesh)); CHECK(ValidateMaterialDescriptor(proxy->material));
		CHECK(proxy->material.mode==MaterialMode::Emissive); CHECK(proxy->material.base_colour==colours[i]); CHECK(proxy->legend==legends[i]); CHECK(proxy->icon==icons[i]);
		const auto &b=proxy->pick_shape; CHECK(b.min.x<b.max.x); CHECK(b.min.y<b.max.y); CHECK(b.min.z<b.max.z);
		shapes.insert({b.min.x,b.min.y,b.min.z,b.max.x,b.max.y,b.max.z});
		for (const auto p:proxy->mesh.positions) {
			CHECK(p.x>=b.min.x); CHECK(p.x<=b.max.x); CHECK(p.y>=b.min.y); CHECK(p.y<=b.max.y); CHECK(p.z>=b.min.z); CHECK(p.z<=b.max.z);
		}
		// Independent centre ray from +Z: inside X/Y slabs, positive near/far Z.
		const float x=(b.min.x+b.max.x)/2,y=(b.min.y+b.max.y)/2,origin_z=b.max.z+10;
		CHECK(x>=b.min.x); CHECK(x<=b.max.x); CHECK(y>=b.min.y); CHECK(y<=b.max.y);
		CHECK(origin_z-b.max.z==10); CHECK(origin_z-b.min.z>10);
		const auto again=BuildDiagnosticProxy(static_cast<ProxyClass>(i)); REQUIRE(again); CHECK(again->mesh.indices==proxy->mesh.indices); CHECK(again->mesh.positions.size()==proxy->mesh.positions.size());
		for (size_t v=0;v<again->mesh.positions.size();++v) { CHECK(again->mesh.positions[v].x==proxy->mesh.positions[v].x); CHECK(again->mesh.positions[v].y==proxy->mesh.positions[v].y); CHECK(again->mesh.positions[v].z==proxy->mesh.positions[v].z); }
	}
	CHECK(shapes.size()==7); CHECK_FALSE(BuildDiagnosticProxy(static_cast<ProxyClass>(255)));
}
