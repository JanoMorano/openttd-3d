/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_INSPECTION_INPUT_H
#define WORLD3D_PICKING_INSPECTION_INPUT_H
#include "hover_controller.h"
#include "hover_highlight.h"
#include "inspection_tooltip.h"
#include "selection_navigation.h"
#include "../math/camera_matrices.h"
namespace World3D::Picking {
struct InspectionInputFrame {HoverSampleInput sample;bool focused=true,blocked=false,dragging=false,under=false;uint64_t lifecycle_revision=0;};
class InspectionInput {
	HoverController hover;InspectionTooltipController tooltip;
	bool highlight=true;
	std::optional<std::tuple<uint64_t,uint64_t,bool>> scene;
	uint64_t input_revision=0;
	std::optional<uint64_t> lifecycle;
public:
	const std::optional<PickResult> &Hover() const {return this->hover.Current();}
	const std::optional<InspectionTooltip> &Tooltip() const {return this->tooltip.Current();}
	std::optional<HoverRenderItem> Highlight() const {return BuildHoverHighlight(this->Hover(),this->highlight);}
	void ToggleHighlight() {this->highlight=!this->highlight;}
	template<typename Query,typename Resolve> void Update(uint64_t now,const InspectionInputFrame &frame,const Backend::PointerCaptureController &capture,Query &&query,Resolve &&resolve) {
		auto sample=frame.sample;
		const bool reset=this->lifecycle && *this->lifecycle!=frame.lifecycle_revision;this->lifecycle=frame.lifecycle_revision;
		const auto identity=std::tuple{sample.scene_revision,sample.camera_revision,frame.under};
		if(!this->scene || *this->scene!=identity) {this->scene=identity;++this->input_revision;}
		sample.scene_revision=this->input_revision;
		if(!frame.focused || frame.blocked || reset)sample.route.consumer=Backend::PointerConsumer::None;
		this->hover.Update(now,sample,capture,std::forward<Query>(query));
		this->tooltip.Update(now,this->hover.Current(),sample.route.consumer!=Backend::PointerConsumer::World || frame.dragging || capture.IsHeld(),std::forward<Resolve>(resolve));
	}
};
/** Bounds-frustum overlap,then centre projection clamped for partially visible
 * objects. A centre behind the near plane uses a positive-W corner instead. */
inline std::optional<Backend::LogicalPoint> SelectionScreenPoint(const CameraMatrices &camera,Bounds3 bounds,const Backend::OverlayRect &viewport) {
	if(viewport.IsEmpty() || !IsFinite(camera.view_projection) || !IsFinite(bounds) || bounds.min.x>bounds.max.x || bounds.min.y>bounds.max.y || bounds.min.z>bounds.max.z)return {};
	const auto clip=[&](Vec3 p) {std::array<double,4> out{};const auto &m=camera.view_projection.values;for(size_t i=0;i<4;++i)out[i]=double(m[i])*p.x+double(m[4+i])*p.y+double(m[8+i])*p.z+m[12+i];return out;};
	std::array<std::array<double,4>,8> corners;
	for(size_t i=0;i<8;++i)corners[i]=clip({i&1?bounds.max.x:bounds.min.x,i&2?bounds.max.y:bounds.min.y,i&4?bounds.max.z:bounds.min.z});
	for(size_t plane=0;plane<7;++plane)if(std::all_of(corners.begin(),corners.end(),[&](const auto &p) {switch(plane) {case 0:return p[0]<-p[3];case 1:return p[0]>p[3];case 2:return p[1]<-p[3];case 3:return p[1]>p[3];case 4:return p[2]<0;case 5:return p[2]>p[3];default:return p[3]<=0;}}))return {};
	auto centre=clip({(bounds.min.x+bounds.max.x)*.5f,(bounds.min.y+bounds.max.y)*.5f,(bounds.min.z+bounds.max.z)*.5f});
	if(centre[3]<=0)centre=*std::find_if(corners.begin(),corners.end(),[](const auto &p){return p[3]>0;});
	return Backend::LogicalPoint{viewport.left+(std::clamp(centre[0]/centre[3],-1.,1.)+1)*.5*viewport.width,viewport.top+(1-std::clamp(centre[1]/centre[3],-1.,1.))*.5*viewport.height};
}
}
#endif
