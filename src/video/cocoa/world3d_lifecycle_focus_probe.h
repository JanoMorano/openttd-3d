/* Dormant production observer for W02-013/014; it never owns Cocoa or OGRE. */
#ifndef WORLD3D_LIFECYCLE_FOCUS_PROBE_H
#define WORLD3D_LIFECYCLE_FOCUS_PROBE_H

#include "world3d_lifecycle_focus_probe_validation.h"

class World3DLifecycleFocusProbe {
public:
	enum class Action : uint8_t { None, Resize, ToggleFullscreen, Miniaturize };
	bool IsEnabled() const;
	Action NextAction(bool main_thread, uint32_t product_windows, uint64_t pid);
	/** Records the only admissible physical focus admission: normal Ctrl+F3 keyDown changed inactive to active. */
	void WitnessFocusAdmissionKeyDown(bool ctrl_f3, bool was_active, bool active, uint64_t pid, uint64_t window_number);
	void PollFocusRequest(uint64_t pid, uint64_t window_number);
	void WitnessBackingStore(const World3DLifecycleFocusFrame &frame);
	void WitnessAppKit(const char *notification, bool capture_released);
	/** Called only after the normal mouse dispatcher accepted an unconsumed 3D drag. */
	void WitnessViewportDrag(uint64_t pid);
	/** Called by Cocoa after the real pointer-association call has returned. */
	void WitnessMouseAssociation(uint64_t pid, uint64_t window_number, bool locked, bool success);
	/** Called after normal OpenTTD key dispatch, never by the external runner. */
	void WitnessKeyRelease(const char *cause, bool capture_released);
	void WitnessMouseUpDispatcher(bool dispatched);
	void WitnessKeyDispatch(uint16_t keycode, bool handled);
	/** Consume one schema-2 non-shippable native-fault arm request. */
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	bool TakeW02014NativeFaultArmRequest();
	void WitnessW02014NativeFailure(const World3DLifecycleFocusW02014NativeFailureWitness &witness, bool capture_released);
#endif
	void WitnessFailure(const char *reason, bool capture_released);
};

World3DLifecycleFocusProbe &GetWorld3DLifecycleFocusProbe();

#endif
