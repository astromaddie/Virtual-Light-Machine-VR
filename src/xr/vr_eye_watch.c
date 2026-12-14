#include <math.h>
#include <string.h>

#include "vr_eye_watch.h"

static uint32_t scaled(uint32_t recommended, uint32_t max, float scale) {
	// (vr_xr_scaled_size's rounding and clamp, kept here so that this file needs no OpenXR)
	if (!(scale > 0)) {
		scale = 1;
	}
	double s = floor((double)recommended * (double)scale + 0.5);
	if (s < 1) {
		s = 1;
	}
	if (max > 0 && s > (double)max) {
		s = (double)max;
	}
	return (uint32_t)s;
}

void vr_eye_watch_size(const uint32_t recommended[2][2], const uint32_t max[2][2], float scale, uint32_t out[2][2]) {
	for (int e = 0; e < 2; e++) {
		if (recommended[e][0] == 0 || recommended[e][1] == 0) {
			out[e][0] = out[e][1] = 0;
			continue;
		}
		out[e][0] = scaled(recommended[e][0], max[e][0], scale);
		out[e][1] = scaled(recommended[e][1], max[e][1], scale);
	}
}

static bool same(const uint32_t a[2][2], const uint32_t b[2][2]) {
	return memcmp(a, b, sizeof(uint32_t) * 4) == 0;
}

static bool usable(const uint32_t s[2][2]) {
	return s[0][0] && s[0][1] && s[1][0] && s[1][1];
}

void vr_eye_watch_start(vr_eye_watch_t *w, const uint32_t live[2][2], double now) {
	memset(w, 0, sizeof(*w));
	memcpy(w->live, live, sizeof(w->live));
	w->started = true;
	w->next_check = now + VR_EYE_WATCH_POLL_S;
}

bool vr_eye_watch_due(const vr_eye_watch_t *w, double now) {
	return w->started && now >= w->next_check;
}

bool vr_eye_watch_step(vr_eye_watch_t *w, double now, const uint32_t size[2][2]) {
	if (!w->started) {
		return false;
	}
	// (a refused size stays refused while the runtime keeps saying it)
	if (usable(size) && w->has_refused && !same(size, w->refused)) {
		w->has_refused = false;
	}
	if (!usable(size) || same(size, w->live) || w->has_refused) {
		w->settling = false;
		w->next_check = now + VR_EYE_WATCH_POLL_S;
		return false;
	}
	if (!w->settling || !same(size, w->seen)) {
		memcpy(w->seen, size, sizeof(w->seen));
		w->settling = true;
		w->seen_at = now;
		w->next_check = now + VR_EYE_WATCH_QUICK_S;
		return false;
	}
	if (now - w->seen_at + 1e-9 < VR_EYE_WATCH_SETTLE_S) {
		w->next_check = now + VR_EYE_WATCH_QUICK_S;
		return false;
	}
	memcpy(w->live, size, sizeof(w->live));
	w->settling = false;
	w->next_check = now + VR_EYE_WATCH_POLL_S;
	return true;
}

void vr_eye_watch_refuse(vr_eye_watch_t *w, const uint32_t size[2][2], const uint32_t kept[2][2]) {
	memcpy(w->refused, size, sizeof(w->refused));
	w->has_refused = true;
	memcpy(w->live, kept, sizeof(w->live));
	w->settling = false;
}
