/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_COCOA_INSPECTION_SMOKE_H
#define WORLD3D_COCOA_INSPECTION_SMOKE_H
#include <filesystem>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
inline bool World3DInspectionSmokeAdmission(std::string_view mode,std::string_view output) {
	const std::filesystem::path path(output);const auto name=path.filename().string();
	return mode=="inspection-smoke-v1" && path.is_absolute() && path.parent_path().filename()=="W10-017" && (name=="run-1" || name=="run-2" || name=="run-3" || name=="run-4");
}
inline bool World3DInspectionSmokeWindowCheck(std::pair<uint32_t,uint32_t> expected,std::optional<std::pair<uint32_t,uint32_t>> actual,unsigned count,bool presented,bool png) {return actual && *actual==expected && count==1 && presented && png;}
class VideoDriver_Cocoa;
bool IsWorld3DInspectionSmokeEnabled();
void TickWorld3DInspectionSmoke(VideoDriver_Cocoa *);
#endif
