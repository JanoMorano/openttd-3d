/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file snapshot_exchange.h One-slot SPSC shared immutable publication. */

#ifndef WORLD3D_SNAPSHOT_SNAPSHOT_EXCHANGE_H
#define WORLD3D_SNAPSHOT_SNAPSHOT_EXCHANGE_H

#include "snapshot_builder.h"
#include <mutex>

namespace World3D::Snapshot {

struct SnapshotExchangeStats { size_t depth = 0; uint64_t published = 0, superseded = 0; };

/** Only the complete root crosses threads; the mailbox never captures source data. */
class SnapshotExchange {
public:
	bool Publish(std::shared_ptr<const WorldSnapshot> root)
	{
		std::lock_guard lock(this->mutex);
		if (this->closed || !root || (this->latest && root->revision <= this->latest->revision)) return false;
		if (this->latest && this->latest->revision > this->acknowledged_revision) ++this->superseded;
		this->latest = std::move(root); ++this->published;
		return true;
	}
	std::shared_ptr<const WorldSnapshot> ReadLatest()
	{
		std::lock_guard lock(this->mutex);
		if (this->latest) this->acknowledged_revision = this->latest->revision;
		return this->latest;
	}
	void Close()
	{
		std::lock_guard lock(this->mutex);
		this->closed = true; this->latest.reset();
	}
	void Open()
	{
		std::lock_guard lock(this->mutex);
		this->latest.reset(); this->closed = false;
		this->published = this->superseded = this->acknowledged_revision = 0;
	}
	size_t Depth() const { std::lock_guard lock(this->mutex); return this->latest ? 1 : 0; }
	uint64_t PublishedCount() const { std::lock_guard lock(this->mutex); return this->published; }
	uint64_t SupersededCount() const { std::lock_guard lock(this->mutex); return this->superseded; }
	SnapshotExchangeStats Statistics() const { std::lock_guard lock(this->mutex); return {this->latest ? size_t{1} : size_t{0}, this->published, this->superseded}; }
private:
	mutable std::mutex mutex;
	std::shared_ptr<const WorldSnapshot> latest;
	uint64_t published = 0, superseded = 0, acknowledged_revision = 0;
	bool closed = false;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_SNAPSHOT_EXCHANGE_H */
