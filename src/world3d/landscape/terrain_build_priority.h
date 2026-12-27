/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_BUILD_PRIORITY_H
#define WORLD3D_LANDSCAPE_TERRAIN_BUILD_PRIORITY_H
#include "chunk_coordinates.h"
#include <map>
#include <tuple>
#include <stdexcept>
namespace World3D::Landscape {
enum class TerrainJobBand : uint8_t { UnderCamera,Visible,Margin,Prefetch };
struct TerrainBuildRequest { ChunkKey key; uint64_t revision=0; TerrainJobBand band=TerrainJobBand::Visible; double distance_squared=0; bool dirty=false; };
class TerrainBuildPriority {
public:
	explicit TerrainBuildPriority(size_t limit=256) : limit(limit) { if (limit<64 || limit>1024) throw std::invalid_argument("invalid terrain priority limit"); }
	bool Upsert(const TerrainBuildRequest &request)
	{
		if (!request.revision || request.band>TerrainJobBand::Prefetch || !std::isfinite(request.distance_squared) || request.distance_squared<0) return false;
		const auto found=this->requests.find(request.key);
		if (found!=this->requests.end()) { if (request.revision<found->second.revision) return false; found->second=request; return true; }
		if (this->requests.size()>=this->limit) {
			const auto worst=std::max_element(this->requests.begin(),this->requests.end(),[](const auto &a,const auto &b) { return Better(a.second,b.second); });
			if (!Better(request,worst->second)) return false; this->requests.erase(worst);
		}
		this->requests.emplace(request.key,request); return true;
	}
	std::optional<TerrainBuildRequest> Take()
	{
		if (this->requests.empty()) return {};
		const auto next=std::min_element(this->requests.begin(),this->requests.end(),[](const auto &a,const auto &b) { return Better(a.second,b.second); });
		const auto request=next->second; this->requests.erase(next); return request;
	}
	bool Remove(ChunkKey key) { return this->requests.erase(key)!=0; }
	size_t Size() const { return this->requests.size(); }
private:
	size_t limit;
	std::map<ChunkKey,TerrainBuildRequest> requests;
	static bool Better(const TerrainBuildRequest &a,const TerrainBuildRequest &b) { return std::tuple{a.band,a.distance_squared,!a.dirty,a.key}<std::tuple{b.band,b.distance_squared,!b.dirty,b.key}; }
};
}
#endif
