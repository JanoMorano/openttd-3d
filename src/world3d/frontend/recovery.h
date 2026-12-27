/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_RECOVERY_H
#define WORLD3D_FRONTEND_RECOVERY_H
#include "lifecycle.h"
#include "session.h"
namespace World3D::Frontend {
/** Quiesce presentation and generation before native resource teardown; session may not exist before menu. */
void QuiesceAfterRendererFailure(FrontendSession *session, FrontendLifecycle &lifecycle);
}
#endif
