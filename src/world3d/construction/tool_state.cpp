/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "tool_state.h"
#include "../world3d.h"
#include "../../tilehighlight_func.h"
#include "../../window_gui.h"
#include "../../gfx_func.h"
#include "../../safeguards.h"
namespace World3D::Construction {
std::optional<WorldToolState> ReadWorldToolState() {
	if(!World3D::IsActive() || _thd.place_mode==HT_NONE || !_thd.GetCallbackWnd())return {};
	return WorldToolState{_thd.window_class,_thd.window_number,_thd.place_mode,
		_thd.select_method,_thd.select_proc,_special_mouse_mode,_thd.selstart,
		_thd.selend,_thd.size,_cursor.sprites,_ctrl_pressed,_shift_pressed};
}
}
