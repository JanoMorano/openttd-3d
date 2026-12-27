/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "recovery.h"
namespace World3D::Frontend {
void QuiesceAfterRendererFailure(FrontendSession *session, FrontendLifecycle &lifecycle)
{
	lifecycle.Fail();
	if (session != nullptr) session->Stop();
}
}
