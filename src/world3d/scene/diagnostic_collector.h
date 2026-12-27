/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_DIAGNOSTIC_COLLECTOR_H
#define WORLD3D_SCENE_DIAGNOSTIC_COLLECTOR_H
#include "../backend/result.h"
#include <map>
#include <optional>
namespace World3D::Scene {
enum class DiagnosticSeverity { Recoverable, Fatal };
struct DiagnosticCount { uint64_t total=0, suppressed=0; };
struct DiagnosticNotice { DiagnosticCount count; std::optional<Backend::Error> detail; };
class DiagnosticCollector {
public:
	DiagnosticNotice Report(std::string_view asset,uint64_t revision,const Backend::Error &error,DiagnosticSeverity severity)
	{
		auto &count=this->counts[{std::string(asset),revision}]; ++count.total;
		if (severity==DiagnosticSeverity::Fatal || count.total==1) return {count,error};
		++count.suppressed; return {count,std::nullopt};
	}
	DiagnosticCount Summary(std::string_view asset,uint64_t revision) const
	{
		const auto found=this->counts.find({std::string(asset),revision});
		return found==this->counts.end() ? DiagnosticCount{} : found->second;
	}
	void Reload(std::string_view asset) { std::erase_if(this->counts,[asset](const auto &entry) { return entry.first.first==asset; }); }
private:
	std::map<std::pair<std::string,uint64_t>,DiagnosticCount> counts;
};
}
#endif
