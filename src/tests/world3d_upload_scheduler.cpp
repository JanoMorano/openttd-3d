/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/upload_scheduler.h"
#include <thread>
#include <iostream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
using Backend::Status;
TEST_CASE("W08-014 100MiB owned upload fixture drains with exact frame byte budget")
{
	constexpr size_t MiB=1024*1024; uint64_t now=0; UploadScheduler scheduler({},[&] { return now; });
	auto source=std::make_shared<std::vector<uint8_t>>(100*MiB,0xa5),target=std::make_shared<std::vector<uint8_t>>(100*MiB,0);
	for (size_t i=0;i<100;++i) REQUIRE(scheduler.Enqueue({MiB,false,[source,target,i,&now] { std::copy_n(source->begin()+i*MiB,MiB,target->begin()+i*MiB); now+=100000; return Status::Ok(); }}));
	CHECK(scheduler.Backlog()==100); CHECK(scheduler.BacklogBytes()==100*MiB);
	size_t frames=0,executed=0; double maximum_ms=0;
	while (scheduler.Backlog()) {
		const auto begin=std::chrono::steady_clock::now(); const auto frame=scheduler.Pump(); REQUIRE(frame);
		maximum_ms=std::max(maximum_ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());
		CHECK(frame.Value().bytes<=8*MiB); CHECK(frame.Value().elapsed_ns<=2000000); CHECK(frame.Value().bypasses==0);
		executed+=frame.Value().executed; ++frames; REQUIRE(frames<=13);
	}
	CHECK(frames==13); CHECK(executed==100); CHECK(scheduler.BacklogBytes()==0); CHECK(*source==*target);
	std::cout<<"W08-014 copied_bytes="<<100*MiB<<" frames="<<frames<<" maximum_actual_frame_ms="<<maximum_ms<<"\n";
}
TEST_CASE("W08-014 time admission critical bypass and failed uploads are explicit")
{
	uint64_t now=0; UploadScheduler scheduler({1024,2000000},[&] { return now; });
	int calls=0; const auto work=[&] { ++calls; now+=1000000; return Status::Ok(); };
	REQUIRE(scheduler.Enqueue({1,false,work})); REQUIRE(scheduler.Enqueue({1,false,work})); REQUIRE(scheduler.Enqueue({1,false,work}));
	const auto frame=scheduler.Pump(); REQUIRE(frame); CHECK(frame.Value().executed==2); CHECK(calls==2); CHECK(scheduler.Backlog()==1);
	REQUIRE(scheduler.Enqueue({2048,true,work})); REQUIRE(scheduler.Enqueue({2048,true,work}));
	const auto critical=scheduler.Pump(); REQUIRE(critical); CHECK(critical.Value().bypasses==1); CHECK(critical.Value().executed==2); CHECK(scheduler.Backlog()==1);
	const auto last=scheduler.Pump(); REQUIRE(last); CHECK(last.Value().bypasses==1); CHECK(last.Value().executed==1); CHECK(scheduler.Backlog()==0);
	CHECK_FALSE(scheduler.Enqueue({2048,false,work}));
	UploadScheduler timed({},[&] { return now; }); REQUIRE(timed.Enqueue({1,false,[&] { now+=3000000; return Status::Ok(); }}));
	const auto overrun=timed.Pump(); REQUIRE(overrun); CHECK(overrun.Value().overrun_ns==1000000);
	REQUIRE(timed.Enqueue({1,false,[] { return Backend::Failure(Backend::ErrorCategory::Internal,"upload failed"); }})); CHECK_FALSE(timed.Pump()); CHECK(timed.Backlog()==0);
	bool wrong_succeeded=true; std::thread worker([&] { wrong_succeeded=bool(timed.Pump()); }); worker.join(); CHECK_FALSE(wrong_succeeded);
}
