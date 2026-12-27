/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "camera_controller.h"
namespace World3D::Frontend {
bool CameraController::Start(CameraState state, CameraDomain domain, Backend::SurfaceExtent extent)
{
	if (!extent.IsValid()) return false;
	domain.aspect=float(extent.logical_width)/extent.logical_height;
	if (!ValidateCameraState(state,domain)) return false;
	this->Cancel(); this->state=state; this->domain=domain; this->extent=extent; this->ready=true; return true;
}
bool CameraController::Resize(Backend::SurfaceExtent extent)
{
	if (!this->ready || !extent.IsValid()) return false;
	return this->Start(this->state,this->domain,extent);
}
CameraIntent CameraController::Input(const UI::UiInputResult &r)
{
	using namespace UI; using namespace Backend;
	if(r.cancel_world) this->Cancel();
	if(r.action && r.action->kind==UiActionKind::Cancel && r.action->target==0) { this->Cancel(); return CameraIntent::ReturnMenu; }
	if(!this->ready || r.consumed || !r.world) return CameraIntent::None;
	const auto &e=*r.world;
	const char32_t character=e.text.size()==1?static_cast<unsigned char>(e.text.front()):0;
	if(e.kind==UiEventKind::FocusLost) this->Cancel();
	if(e.kind==UiEventKind::KeyDown) this->keyboard.KeyDown(this->state,this->domain,{character,false,false,true,e.control,e.command,e.alt},e.shift,e.repeat,{false,false,true});
	if(e.kind==UiEventKind::KeyUp) this->keyboard.KeyUp(character);
	if(e.kind==UiEventKind::Up && e.button==this->drag) this->Cancel();
	const bool inside=std::isfinite(e.point.x) && std::isfinite(e.point.y) && e.point.x>=0 && e.point.y>=0 && e.point.x<this->extent.logical_width && e.point.y<this->extent.logical_height;
	if(e.kind==UiEventKind::Down && inside && !this->Captured()) {
		const PointerRoute route{PointerConsumer::World,0};
		if(e.button==UiButton::Middle && this->pan.Begin(this->state,this->domain,this->extent,e.point,route,true,this->capture)) this->drag=e.button;
		if(e.button==UiButton::Right && this->rotate.Begin(this->state,this->domain,this->extent,e.point,route,true,this->capture)) this->drag=e.button;
	}
	if(e.kind==UiEventKind::Move && inside) {
		if(this->drag==UiButton::Middle) this->pan.Update(this->state,this->domain,this->extent,e.point,this->capture);
		if(this->drag==UiButton::Right) this->rotate.Update(this->state,this->domain,this->extent,e.point,this->capture);
	}
	if(e.kind==UiEventKind::Scroll && inside && !this->Captured() && std::isfinite(e.scroll_y)) {
		this->wheel_remainder=std::clamp(this->wheel_remainder+std::clamp(e.scroll_y,-32.0,32.0),-32.0,32.0);
		const int notches=int(this->wheel_remainder); this->wheel_remainder-=notches;
		if(notches) ZoomCamera(this->state,this->domain,this->extent,e.point,notches);
	}
	return CameraIntent::None;
}
bool CameraController::Advance(double seconds, bool shift, bool focused)
{
	if(!this->ready || !focused) { this->Cancel(); return false; }
	return this->keyboard.Advance(this->state,this->domain,seconds,shift,{false,false,true});
}
void CameraController::Cancel()
{
	this->pan.End(this->capture); this->rotate.End(this->capture); this->keyboard.Cancel(); this->drag=UI::UiButton::None;
	this->wheel_remainder=0;
}
std::optional<CameraFrame> CameraController::Frame(uint64_t generation) const
{
	if(!this->ready || !generation) return {};
	const auto matrices=BuildCameraMatrices(this->state,this->domain); if(!matrices) return {};
	return CameraFrame{*matrices,this->extent,generation};
}
}
