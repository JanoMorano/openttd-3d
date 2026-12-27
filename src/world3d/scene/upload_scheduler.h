/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_UPLOAD_SCHEDULER_H
#define WORLD3D_SCENE_UPLOAD_SCHEDULER_H
#include "../backend/thread_guard.h"
#include <functional>
#include <deque>
#include <chrono>
#include <algorithm>
#include <stdexcept>
namespace World3D::Scene {
struct UploadBudget { uint64_t bytes=8u*1024*1024,nanoseconds=2000000; };
struct UploadWork { uint64_t bytes; bool critical; std::function<Backend::Status()> upload; };
struct UploadFrame { uint64_t bytes=0,elapsed_ns=0,overrun_ns=0; size_t executed=0,bypasses=0,backlog=0; };
class UploadScheduler {
public:
	using Clock=std::function<uint64_t()>;
	explicit UploadScheduler(UploadBudget budget = {},Clock clock = {}) : budget(budget),clock(std::move(clock))
	{
		if (!budget.bytes || !budget.nanoseconds) throw std::invalid_argument("upload budget must be positive");
		if (!this->clock) this->clock=[] { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); };
		this->owner.Claim();
	}
	Backend::Status Enqueue(UploadWork work)
	{
		const auto admitted=this->owner.Admit("enqueue upload"); if (!admitted) return admitted;
		if (!work.upload) return Backend::Failure(Backend::ErrorCategory::InvalidData,"empty upload");
		if (work.bytes>this->budget.bytes && !work.critical) return Backend::Failure(Backend::ErrorCategory::Unsupported,"split oversized ordinary upload");
		this->queued_bytes+=work.bytes; this->queue.push_back(std::move(work)); return Backend::Status::Ok();
	}
	Backend::Result<UploadFrame> Pump()
	{
		const auto admitted=this->owner.Admit("pump uploads"); if (!admitted) return admitted.GetError();
		UploadFrame frame; const uint64_t start=this->clock();
		while (!this->queue.empty()) {
			auto selected=this->queue.begin();
			const uint64_t remaining=frame.bytes>=this->budget.bytes?0:this->budget.bytes-frame.bytes;
			const bool blocked=this->clock()-start>=this->budget.nanoseconds || selected->bytes>remaining;
			if (blocked) {
				if (frame.bypasses) break;
				selected=std::find_if(this->queue.begin(),this->queue.end(),[](const auto &work) { return work.critical; });
				if (selected==this->queue.end()) break;
				++frame.bypasses;
			}
			auto work=std::move(*selected); this->queue.erase(selected); this->queued_bytes-=work.bytes;
			try { const auto status=work.upload(); if (!status) return status.GetError(); }
			catch (const std::exception &error) { return Backend::Error(Backend::ErrorCategory::Internal,error.what()); }
			frame.bytes+=work.bytes; ++frame.executed;
			if (frame.bypasses) break;
		}
		frame.elapsed_ns=this->clock()-start;
		frame.overrun_ns=frame.elapsed_ns>this->budget.nanoseconds?frame.elapsed_ns-this->budget.nanoseconds:0;
		frame.backlog=this->queue.size(); return frame;
	}
	size_t Backlog() const { return this->queue.size(); }
	uint64_t BacklogBytes() const { return this->queued_bytes; }
private:
	UploadBudget budget;
	Clock clock;
	Backend::RenderThreadGuard owner;
	std::deque<UploadWork> queue;
	uint64_t queued_bytes=0;
};
}
#endif
