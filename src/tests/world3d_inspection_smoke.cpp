/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_inspection_smoke.h"
#include "../safeguards.h"
TEST_CASE("W10-017 native smoke admission never arms from another probe or default user output") {
	const auto output=(std::filesystem::current_path()/"W10-017"/"run-2").string();CHECK(World3DInspectionSmokeAdmission("inspection-smoke-v1",output));
	for(const auto mode:{"","inspection-v1","inspection-smoke-v10"})CHECK_FALSE(World3DInspectionSmokeAdmission(mode,"/build/W10-017/run-1"));
	for(const auto path:{"","relative/run-1","/","/build/W10-017/","/build/W10-017/..","/build/W10-017/run-5","/build/other/run-1"})CHECK_FALSE(World3DInspectionSmokeAdmission("inspection-smoke-v1",path));
}
TEST_CASE("W10-017 native window oracle rejects wrong identity duplicate missing present and missing image") {
	using Key=std::pair<uint32_t,uint32_t>;const Key target{24,100};
	CHECK(World3DInspectionSmokeWindowCheck(target,target,1,true,true));
	CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,Key{25,100},1,true,true));CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,Key{24,101},1,true,true));
	CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,{},0,true,true));CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,target,2,true,true));
	CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,target,1,false,true));CHECK_FALSE(World3DInspectionSmokeWindowCheck(target,target,1,true,false));
}
