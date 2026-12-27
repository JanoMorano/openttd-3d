/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_RESOURCE_RETIREMENT_H
#define WORLD3D_SCENE_RESOURCE_RETIREMENT_H
#include "../backend/frame_fence.h"
#include "../backend/thread_guard.h"
#include <functional>
#include <deque>
namespace World3D::Scene {
class ResourceRetirement {
public:
	explicit ResourceRetirement(Backend::IFrameFence &fence) : fence(fence) { this->owner.Claim(); }
	ResourceRetirement(const ResourceRetirement &) = delete;
	ResourceRetirement &operator=(const ResourceRetirement &) = delete;
	~ResourceRetirement() { if (!this->records.empty()) this->DrainIdle(); }
	Backend::Status Retire(uint64_t last_use,std::function<Backend::Status()> destroy)
	{
		const auto admitted=this->owner.Admit("retire resource"); if (!admitted) return admitted;
		const auto progress=this->Query(); if (!progress) return progress.GetError();
		if (!destroy || last_use>progress.Value().submitted) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid retirement generation or callback");
		if (this->records.size()>=256) return Backend::Failure(Backend::ErrorCategory::Unsupported,"retirement queue full");
		this->records.push_back({last_use,std::move(destroy)}); return Backend::Status::Ok();
	}
	Backend::Result<size_t> Collect()
	{
		const auto admitted=this->owner.Admit("collect resources"); if (!admitted) return admitted.GetError();
		const auto progress=this->Query(); if (!progress) return progress.GetError();
		size_t count=0;
		for (auto it=this->records.begin();it!=this->records.end();) {
			if (it->last_use>progress.Value().completed) { ++it; continue; }
			try { const auto status=it->destroy(); if (!status) return status.GetError(); }
			catch (const std::exception &error) { return Backend::Error(Backend::ErrorCategory::Internal,error.what()); }
			it=this->records.erase(it); ++count;
		}
		return count;
	}
	Backend::Result<size_t> DrainIdle()
	{
		const auto admitted=this->owner.Admit("drain resources"); if (!admitted) return admitted.GetError();
		const auto idle=this->fence.WaitIdle(); if (!idle) return idle.GetError();
		return this->Collect();
	}
	size_t Pending() const { return this->records.size(); }
private:
	struct Record { uint64_t last_use; std::function<Backend::Status()> destroy; };
	Backend::IFrameFence &fence;
	Backend::RenderThreadGuard owner;
	Backend::FrameProgress proven;
	std::deque<Record> records;
	Backend::Result<Backend::FrameProgress> Query()
	{
		const auto result=this->fence.Progress(); if (!result) return result.GetError();
		const auto next=result.Value();
		if (next.completed>next.submitted || next.completed<this->proven.completed || next.submitted<this->proven.submitted) return Backend::Error(Backend::ErrorCategory::Internal,"invalid or regressing frame progress");
		this->proven=next; return next;
	}
};
}
#endif
