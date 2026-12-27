/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_SELECTION_NAVIGATION_H
#define WORLD3D_PICKING_SELECTION_NAVIGATION_H
#include "pick_result.h"
#include "../backend/coordinates.h"
#include <map>
#include <vector>
namespace World3D::Picking {
enum class SelectionAction : uint8_t {Next,Previous,Activate,Focus};
struct SelectionNavigationItem {RenderObjectKey key;Backend::LogicalPoint screen;bool visible=true,interactive=true;};
/** Returns an intent only. Native activation must revalidate current lifetime. */
inline std::optional<RenderObjectKey> SelectionNavigationTarget(std::span<const SelectionNavigationItem> input,std::optional<RenderObjectKey> current,SelectionAction action) {
	const auto eligible=[](RenderObjectKey key){return key.IsValid() && key.category!=RenderObjectCategory::Effect;};
	if(action==SelectionAction::Activate || action==SelectionAction::Focus)return current && eligible(*current)?current:std::nullopt;
	if(action!=SelectionAction::Next && action!=SelectionAction::Previous)return {};
	std::map<RenderObjectKey,Backend::LogicalPoint> unique;
	for(const auto &item:input)if(item.visible && item.interactive && eligible(item.key) && std::isfinite(item.screen.x) && std::isfinite(item.screen.y)) {
		const auto [at,added]=unique.emplace(item.key,item.screen);
		if(!added && std::tie(item.screen.y,item.screen.x)<std::tie(at->second.y,at->second.x))at->second=item.screen;
	}
	std::vector<SelectionNavigationItem> items;for(const auto &[key,point]:unique)items.push_back({key,point});
	std::sort(items.begin(),items.end(),[](const auto &a,const auto &b){return std::tie(a.screen.y,a.screen.x,a.key)<std::tie(b.screen.y,b.screen.x,b.key);});
	if(items.empty())return {};
	const auto found=std::find_if(items.begin(),items.end(),[&](const auto &item){return current && item.key==*current;});
	const size_t count=items.size(),index=found==items.end()?(action==SelectionAction::Next?count-1:0):size_t(found-items.begin());
	return items[(index+(action==SelectionAction::Next?1:count-1))%count].key;
}
}
#endif
