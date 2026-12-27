/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_WORK_QUEUE_H
#define WORLD3D_SCENE_WORK_QUEUE_H
#include <atomic>
#include <thread>
#include <functional>
#include <optional>
#include <exception>
#include <cstdint>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <stdexcept>
#include <algorithm>
#include <vector>
#include <stop_token>
namespace World3D::Scene {
struct WorkCancellation {
	std::stop_token shutdown;
	const std::atomic<uint64_t> &current;
	uint64_t revision;
	bool Cancelled() const { return this->shutdown.stop_requested() || this->current.load()!=this->revision; }
};
struct WorkQueueStats { size_t pending=0,active=0,ready=0; };
template <typename T> struct WorkResult { uint64_t revision=0; std::optional<T> value; std::exception_ptr error; };
template <typename T> class World3DWorkQueue {
public:
	explicit World3DWorkQueue(std::optional<unsigned> requested = {})
	{
		const auto hardware=std::thread::hardware_concurrency();
		this->worker_count=requested.value_or(std::min(8u,hardware>2?hardware-2:1u));
		if (!this->worker_count || this->worker_count>8) throw std::invalid_argument("worker count must be1–8");
		for (unsigned i=0;i<this->worker_count;++i) this->workers.emplace_back([this](std::stop_token stop) { this->Run(stop); });
	}
	World3DWorkQueue(const World3DWorkQueue &) = delete;
	World3DWorkQueue &operator=(const World3DWorkQueue &) = delete;
	~World3DWorkQueue() { this->Shutdown(); }
	bool SetRevision(uint64_t revision)
	{
		std::lock_guard lock(this->mutex);
		if (this->closed || revision<=this->current.load()) return false;
		this->current.store(revision); this->jobs.clear(); this->ready.clear(); return true;
	}
	bool Submit(uint64_t revision,std::function<T(const WorkCancellation &)> work)
	{
		std::lock_guard lock(this->mutex);
		if (this->closed || !work || !revision || revision!=this->current.load() || this->jobs.size()+this->active+this->ready.size()>=256) return false;
		this->jobs.push_back({revision,std::move(work)}); this->condition.notify_one(); return true;
	}
	std::optional<WorkResult<T>> TryPop()
	{
		std::lock_guard lock(this->mutex);
		if (this->ready.empty()) return {};
		auto result=std::move(this->ready.front()); this->ready.pop_front(); return result;
	}
	WorkQueueStats Statistics() const { std::lock_guard lock(this->mutex); return {this->jobs.size(),this->active,this->ready.size()}; }
	unsigned Workers() const { return this->worker_count; }
	void Shutdown()
	{
		{ std::lock_guard lock(this->mutex); if (this->closed) return; this->closed=true; this->jobs.clear(); this->ready.clear(); }
		for (auto &worker:this->workers) worker.request_stop(); this->condition.notify_all();
		for (auto &worker:this->workers) if (worker.joinable()) worker.join();
		this->workers.clear();
	}
private:
	struct Job { uint64_t revision; std::function<T(const WorkCancellation &)> work; };
	mutable std::mutex mutex;
	std::condition_variable_any condition;
	std::atomic<uint64_t> current{0};
	std::deque<Job> jobs;
	std::deque<WorkResult<T>> ready;
	size_t active=0;
	unsigned worker_count=0;
	bool closed=false;
	std::vector<std::jthread> workers;
	void Run(std::stop_token stop)
	{
		for (;;) {
			Job job;
			{
				std::unique_lock lock(this->mutex);
				this->condition.wait(lock,stop,[this] { return this->closed || !this->jobs.empty(); });
				if (this->closed || stop.stop_requested()) return;
				job=std::move(this->jobs.front()); this->jobs.pop_front(); ++this->active;
			}
			const WorkCancellation cancel{stop,this->current,job.revision}; WorkResult<T> result; result.revision=job.revision;
			if (!cancel.Cancelled()) { try { result.value.emplace(job.work(cancel)); } catch (...) { result.error=std::current_exception(); } }
			{
				std::lock_guard lock(this->mutex); --this->active;
				if (!this->closed && !cancel.Cancelled() && (result.value || result.error)) this->ready.push_back(std::move(result));
			}
		}
	}
};
}
#endif
