#ifndef VR_EYE_WATCH_H
#define VR_EYE_WATCH_H

#include <stdbool.h>
#include <stdint.h>

// THE EYE SIZE FOLLOWED LIVE (a PC's, local change: PROVENANCE.md). SteamVR's Render Resolution for an app changes
// the size it recommends, but OpenXR has no event for that, so a running session asks again now and then (one
// xrEnumerateViewConfigurationViews) and remakes its eye swapchains when the size it works out has changed. This is
// the deciding part, with no OpenXR in it (tests/test_eye_watch.c): when to ask, and when a new size is taken.
//
// It asks once a second while nothing changes, and four times a second while a new size is settling. A new size is
// taken once the runtime has said the same one for VR_EYE_WATCH_SETTLE_S, so a slider being dragged costs one remake
// after it stops, not one a second while it moves. A size that could not be made is not asked for again until the
// runtime says something else.

#define VR_EYE_WATCH_POLL_S 1.0
#define VR_EYE_WATCH_QUICK_S 0.25
#define VR_EYE_WATCH_SETTLE_S 0.5

typedef struct {
	bool started;
	uint32_t live[2][2];    // [eye][width, height]: the swapchains' size now
	uint32_t seen[2][2];    // a different size the runtime has said, settling
	bool settling;
	double seen_at;         // when `seen` was first read
	uint32_t refused[2][2]; // the last size that could not be made
	bool has_refused;
	double next_check;
} vr_eye_watch_t;

// Pure: a PC's eye size, the runtime's recommendation times resolution_scale, kept within 1..max (vr_xr_scaled_size).
// An eye with no recommendation gets 0 x 0, which vr_eye_watch_step never takes.
void vr_eye_watch_size(const uint32_t recommended[2][2], const uint32_t max[2][2], float scale, uint32_t out[2][2]);

// Starts watching from the swapchains' size, the first check a second after `now`.
void vr_eye_watch_start(vr_eye_watch_t *w, const uint32_t live[2][2], double now);

// Whether the runtime should be asked now.
bool vr_eye_watch_due(const vr_eye_watch_t *w, double now);

// Takes the size worked out from what the runtime said at `now`. True when the eyes should now be made that size; it
// is then the live one. Call vr_eye_watch_refuse if they could not be.
bool vr_eye_watch_step(vr_eye_watch_t *w, double now, const uint32_t size[2][2]);

// The eyes could not be made at `size`, and `kept` is what they are still: not tried again until the runtime changes.
void vr_eye_watch_refuse(vr_eye_watch_t *w, const uint32_t size[2][2], const uint32_t kept[2][2]);

#endif
