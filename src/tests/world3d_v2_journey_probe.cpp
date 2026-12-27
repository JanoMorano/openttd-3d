/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_frontend_probe.h"
TEST_CASE("W38-001 probe acts only on enabled focused real native frames without Classic work")
{
	World3DProbeFrame frame{true,3,2,{0,0,0,0}};
	CHECK_FALSE(World3DProbeCanAct(false,frame)); CHECK(World3DProbeCanAct(true,frame));
	frame.focused=false; CHECK_FALSE(World3DProbeCanAct(true,frame)); frame.focused=true;
	frame.ticks=0; CHECK_FALSE(World3DProbeCanAct(true,frame)); frame.ticks=3;
	frame.presents=0; CHECK_FALSE(World3DProbeCanAct(true,frame)); frame.presents=2;
	for(size_t i=0;i<4;++i) { frame.classic[i]=1; CHECK_FALSE(World3DProbeCanAct(true,frame)); frame.classic[i]=0; }
}
TEST_CASE("W38-001 probe rejects unavailable gameplay and arbitrary control requests")
{
	for(uint32_t id : {200,204,205,501,504,505,507,407}) CHECK(World3DProbeAllowsControl(id));
	for(uint32_t id : std::array<uint32_t,7>{0,201,202,203,500,999,UINT32_MAX}) CHECK_FALSE(World3DProbeAllowsControl(id));
	CHECK_FALSE(World3DProbeAllowsControl(8301)); CHECK(World3DProbeAllowsControl(8301,true)); CHECK_FALSE(World3DProbeAllowsControl(8302,true));
}
