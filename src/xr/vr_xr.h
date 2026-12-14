#ifndef VR_XR_H
#define VR_XR_H

#include <stdbool.h>
#include <stdint.h>

// Before any OpenXR header: the OpenGL types (XrSwapchainImageOpenGLKHR, the
// requirements) need no platform headers. The Xlib binding is built in vr_gl.c.
#define XR_USE_GRAPHICS_API_OPENGL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "vr_types.h"
#include "vr_clock.h"
#include "vr_eye_watch.h"

// The OpenXR host: instance, system, session lifecycle, spaces, swapchains and
// the frame loop. It calls the runtime only through vr_xr_api_t, so the
// lifecycle can be tested with a fake runtime. It knows nothing about SDL or
// the GL context; vr_gl.c supplies the graphics binding.

#define XR_VALVE_FRAME_CONTROLLER_EXTENSION_NAME "XR_VALVE_frame_controller_interaction"

#define VR_SWAPCHAIN_MAX_IMAGES 8
#define VR_MAX_REFRESH_RATES 16

#define VR_GL_SRGB8_ALPHA8 0x8C43
#define VR_GL_SRGB8 0x8C41
#define VR_GL_RGBA8 0x8058

typedef struct {
	PFN_xrGetInstanceProcAddr get_instance_proc_addr;
	PFN_xrEnumerateInstanceExtensionProperties enumerate_instance_extension_properties;
	PFN_xrCreateInstance create_instance;
	PFN_xrDestroyInstance destroy_instance;
	PFN_xrGetInstanceProperties get_instance_properties;
	PFN_xrResultToString result_to_string;
	PFN_xrGetSystem get_system;
	PFN_xrGetSystemProperties get_system_properties;
	PFN_xrEnumerateViewConfigurationViews enumerate_view_configuration_views;
	PFN_xrEnumerateEnvironmentBlendModes enumerate_environment_blend_modes;
	PFN_xrCreateSession create_session;
	PFN_xrDestroySession destroy_session;
	PFN_xrCreateReferenceSpace create_reference_space;
	PFN_xrDestroySpace destroy_space;
	PFN_xrLocateSpace locate_space;
	PFN_xrEnumerateSwapchainFormats enumerate_swapchain_formats;
	PFN_xrCreateSwapchain create_swapchain;
	PFN_xrDestroySwapchain destroy_swapchain;
	PFN_xrEnumerateSwapchainImages enumerate_swapchain_images;
	PFN_xrAcquireSwapchainImage acquire_swapchain_image;
	PFN_xrWaitSwapchainImage wait_swapchain_image;
	PFN_xrReleaseSwapchainImage release_swapchain_image;
	PFN_xrPollEvent poll_event;
	PFN_xrBeginSession begin_session;
	PFN_xrEndSession end_session;
	PFN_xrRequestExitSession request_exit_session;
	PFN_xrWaitFrame wait_frame;
	PFN_xrBeginFrame begin_frame;
	PFN_xrEndFrame end_frame;
	PFN_xrLocateViews locate_views;

	// Actions (core OpenXR 1.0), used by vr_input.c
	PFN_xrStringToPath string_to_path;
	PFN_xrCreateActionSet create_action_set;
	PFN_xrDestroyActionSet destroy_action_set;
	PFN_xrCreateAction create_action;
	PFN_xrSuggestInteractionProfileBindings suggest_interaction_profile_bindings;
	PFN_xrAttachSessionActionSets attach_session_action_sets;
	PFN_xrSyncActions sync_actions;
	PFN_xrGetActionStateBoolean get_action_state_boolean;
	PFN_xrGetActionStateFloat get_action_state_float;
	PFN_xrGetActionStateVector2f get_action_state_vector2f;
	PFN_xrApplyHapticFeedback apply_haptic_feedback;
	PFN_xrStopHapticFeedback stop_haptic_feedback;

	// Extension functions. vr_xr_instance_create() fills these through
	// get_instance_proc_addr once the instance exists.
	PFN_xrGetOpenGLGraphicsRequirementsKHR get_opengl_graphics_requirements;
	PFN_xrEnumerateDisplayRefreshRatesFB enumerate_display_refresh_rates;
	PFN_xrRequestDisplayRefreshRateFB request_display_refresh_rate;
	PFN_xrGetDisplayRefreshRateFB get_display_refresh_rate; // optional: only logged
	PFN_xrGetVisibilityMaskKHR get_visibility_mask; // XR_KHR_visibility_mask (local change: see PROVENANCE.md)
} vr_xr_api_t;

// The runtime through the OpenXR loader (vr_xr_loader.c).
void vr_xr_api_loader(vr_xr_api_t *api);

typedef struct {
	const char *app_name;
	float resolution_scale; // of the runtime's recommended eye size
	int refresh_rate; // Hz to request with XR_FB_display_refresh_rate (the nearest offered one); 0 = do not
	bool force_render; // submit layers even when shouldRender is false (diagnostics)
	// What to do with a view fov whose angles are both inverted (angleLeft >
	// angleRight and angleDown > angleUp), as SteamVR on the Frame reported.
	// VR_FOV_RAW uses it as given, VR_FOV_NEGATE flips all four
	// signs, VR_FOV_SWAP exchanges left/right and up/down. The corrected fov
	// is both rendered and submitted. VR_FOV_FRAME ignores the runtime and uses
	// the Frame's full fov from an earlier measurement.
	int fov_mode;
	// A test: draw each frame for the head as it will be this many display periods
	// after the predicted display time, while submitting it with the predicted
	// pose. 0 draws what is submitted. If the runtime ever shows an image a frame
	// late under the newer pose, 1 makes the picture hold still on a head turn;
	// if it does not, 1 makes it run ahead of the head.
	int draw_ahead;
	// force_render's synthetic views (standby) with the fov fov_mode gives the
	// Frame (VR_FOV_FRAME's measured one) instead of +-0.8 rad: a test's, so that a
	// run in standby draws the eye as wide as a wearer's (local change: PROVENANCE.md)
	bool synthetic_frame_fov;
} vr_xr_config_t;

enum { VR_FOV_RAW = 0, VR_FOV_NEGATE = 1, VR_FOV_SWAP = 2, VR_FOV_FRAME = 3 };

// The fov to render and submit for a located one (pure; tests/vr)
void vr_xr_fix_fov(int mode, int eye, const float in[4], float out[4]);

typedef struct {
	XrSwapchain handle;
	uint32_t width;
	uint32_t height;
	uint32_t image_count;
	XrSwapchainImageOpenGLKHR images[VR_SWAPCHAIN_MAX_IMAGES];
	bool acquired;
	uint32_t acquired_index;
} vr_swapchain_t;

// THE LENS'S MASK (XR_KHR_visibility_mask, local change: see PROVENANCE.md): what of a
// view's picture its lens shows, as the runtime says. Each mesh is triangles (three
// indices each) whose vertices are view-space tangents: (x, y) is the direction
// (x, y, -1) in the view's own space, so the mesh holds however the picture's fov is set.
typedef struct {
	float *vertices; // x, y pairs
	uint32_t *indices;
	uint32_t vertex_count, index_count;
} vr_mask_mesh_t;

typedef struct {
	vr_mask_mesh_t visible; // XR_VISIBILITY_MASK_TYPE_VISIBLE_TRIANGLE_MESH_KHR
	vr_mask_mesh_t hidden;  // XR_VISIBILITY_MASK_TYPE_HIDDEN_TRIANGLE_MESH_KHR
} vr_mask_t;

typedef struct vr_xr {
	vr_xr_api_t api;
	vr_xr_config_t config;
	bool fov_logged[2]; // the first located fov of each view went to the log

	XrInstance instance;
	XrSystemId system_id;
	XrSession session;
	XrSpace local_space;
	XrSpace view_space;
	XrEnvironmentBlendMode blend_mode, full_blend_mode;
	bool alpha_blend_supported;

	char runtime_name[XR_MAX_RUNTIME_NAME_SIZE];
	uint32_t runtime_version_major;
	uint32_t runtime_version_minor;
	uint32_t runtime_version_patch;
	char system_name[XR_MAX_SYSTEM_NAME_SIZE];
	XrVersion gl_min_version;
	XrVersion gl_max_version;

	bool ext_frame_controller; // XR_VALVE_frame_controller_interaction is enabled
	bool ext_refresh_rate; // XR_FB_display_refresh_rate is enabled
	bool ext_eye_gaze; // XR_EXT_eye_gaze_interaction is enabled (local change: see PROVENANCE.md)
	bool ext_visibility_mask; // XR_KHR_visibility_mask is enabled (local change: see PROVENANCE.md)
	vr_mask_t mask[2]; // each view's, fetched when the session is made and again when the runtime says it changed
	uint32_t mask_generation; // goes up each time a view's mask is fetched anew (0: none yet)
	int refresh_rate_chosen; // Hz, 0 when none was requested
	int refresh_rate_granted; // Hz the runtime reported switching to (the change event); 0 until it did
	float refresh_rates[VR_MAX_REFRESH_RATES]; // the rates the runtime offered at the request
	uint32_t refresh_rate_count;

	// Session lifecycle. `state` is the last XrSessionState the runtime sent.
	XrSessionState state;
	bool session_running; // between xrBeginSession and xrEndSession
	bool focused;
	bool exit_requested; // EXITING, LOSS_PENDING or instance loss: leave the loop
	uint32_t focus_gains; // times FOCUSED was entered
	uint32_t recentre_requests; // XrEventDataReferenceSpaceChangePending events seen
	uint32_t local_recentres; // those of them that move the LOCAL space (local change: see PROVENANCE.md)
	int64_t local_recentre_time; // when the latest of those takes effect, on the runtime's clock

	// Eye swapchains, recommended size times resolution_scale
	int64_t color_format;
	bool color_srgb;
	uint32_t eye_recommended[2][2]; // width, height
	uint32_t eye_max[2][2];
	vr_swapchain_t eye[2];
	vr_eye_watch_t eye_watch; // a PC's: the recommendation asked for again while running (vr_xr_eye_size_check)
	bool eye_watch_failed; // its xrEnumerateViewConfigurationViews failed once (logged once)

	// The current frame; valid between vr_xr_frame_begin() and vr_xr_frame_end()
	vr_frame_t frame;
	bool frame_open;
	vr_clock_t clock;
	double frame_dt; // seconds, from the change in predictedDisplayTime; 0 when the sim is frozen
	uint64_t frames_begun;
	uint64_t frames_ended;
} vr_xr_t;

// Pure: the swapchain size for a recommended and a maximum size, scaled and clamped to 1..max.
uint32_t vr_xr_scaled_size(uint32_t recommended, uint32_t max, float scale);

// The Frame's default recommended eye size. Eyes are sized from it, not from
// the runtime's recommendation, because SteamVR's per-app resolution changes
// the recommendation (2160 when set to 2160) and 1.25 x 2160 overshoots to
// 2700 px (lesson 97 in the port playbook). resolution_scale 1.25 = 2160 px.
#define VR_EYE_BASE_PX 1728u

// The base size of one eye dimension: VR_EYE_BASE_PX along the longer side of
// the runtime's recommended rectangle, keeping its aspect (pure; tests/vr)
uint32_t vr_xr_eye_base(uint32_t dim, uint32_t rec_w, uint32_t rec_h);

// Pure: picks the rate to request from the enumerated ones: the nearest to
// `wanted`, the lower one on a tie. 0 when there are none.
int vr_xr_choose_refresh_rate(const float *rates, uint32_t count, int wanted);

// Asks the runtime for the offered rate nearest `wanted` (xrRequestDisplayRefreshRateFB),
// remembering the offered list. Called once, at the start of the session: on the Frame SteamVR
// offers only the title's per-app rate, so the request can't change it (standard.md section 9).
// Nothing is requested when the display already runs at that rate. Returns the rate requested
// or already running, 0 when none.
int vr_xr_request_refresh_rate(vr_xr_t *xr, int wanted);

// The rate the display should now be running at: what the runtime reported switching to,
// else what was requested. 0 when no rate was requested.
int vr_xr_target_refresh_rate(const vr_xr_t *xr);

// Pure: SRGB8_ALPHA8, else SRGB8, else RGBA8 (then *srgb is false); 0 when none is offered.
int64_t vr_xr_choose_color_format(const int64_t *formats, uint32_t count, bool *srgb);

// Creates the instance with XR_KHR_opengl_enable plus whichever optional
// extensions the runtime offers, picks the HMD system and its view size, and
// reads the GL requirements. Call vr_xr_session_create() next. On failure the
// instance is destroyed again and false returned.
bool vr_xr_instance_create(vr_xr_t *xr, const vr_xr_api_t *api, const vr_xr_config_t *config);

// Session with the given XrGraphicsBindingOpenGL*KHR, LOCAL and VIEW spaces,
// the colour format and the two eye swapchains.
bool vr_xr_session_create(vr_xr_t *xr, const void *graphics_binding);

// Fetches view `eye`'s visible and hidden meshes (XR_KHR_visibility_mask) into xr->mask[eye];
// false, with that view's mask empty, if the runtime has none. vr_xr_session_create calls it for
// both views, and vr_xr_poll_events again for a view the runtime says has changed.
bool vr_xr_fetch_visibility_mask(vr_xr_t *xr, int eye);

// THE EYE SIZE FOLLOWED LIVE (a PC's, local change: PROVENANCE.md, vr_eye_watch.h). On Windows: when due, asks the
// runtime for its recommended size again (one xrEnumerateViewConfigurationViews) and returns true, with the size in
// `size`, once a changed one has settled. Call it between frames. On other builds it returns false and asks nothing:
// the Frame's eyes are sized from VR_EYE_BASE_PX, not the recommendation.
bool vr_xr_eye_size_check(vr_xr_t *xr, double now, uint32_t size[2][2]);

// Remakes both eye swapchains at `size`, between frames, with neither image acquired: the new ones are made first and
// the old ones destroyed only once both exist, so a failure leaves the eyes as they were (and that size is not asked
// for again until the runtime changes its mind). Then the lens's mask is fetched again, so that what is worked out
// from it follows. The caller lets go of anything of its own that holds the old images first.
bool vr_xr_eyes_resize(vr_xr_t *xr, const uint32_t size[2][2]);

// Ends the session if it is still running, destroys everything created above.
void vr_xr_destroy(vr_xr_t *xr);

// Swapchains
bool vr_xr_swapchain_create(vr_xr_t *xr, vr_swapchain_t *sc, uint32_t width, uint32_t height);
void vr_xr_swapchain_destroy(vr_xr_t *xr, vr_swapchain_t *sc);
// Acquire and wait; *index is the image to render into. Release when done.
bool vr_xr_swapchain_acquire(vr_xr_t *xr, vr_swapchain_t *sc, uint32_t *index);
bool vr_xr_swapchain_release(vr_xr_t *xr, vr_swapchain_t *sc);

// Drains the runtime's event queue and runs the session state machine:
//   READY: xrBeginSession (PRIMARY_STEREO) and the refresh-rate request.
//   STOPPING: xrEndSession.
//   EXITING, LOSS_PENDING, instance loss: exit_requested.
//   reference-space change pending: recentre_requests++.
// SYNCHRONIZED and VISIBLE keep the session running. SYNCHRONIZED is also what
// a headset in standby sits in.
void vr_xr_poll_events(vr_xr_t *xr);

// Asks the runtime to end the session (a clean exit); keep polling events
// until session_running is false.
void vr_xr_request_exit(vr_xr_t *xr);

// xrWaitFrame, xrBeginFrame and, when shouldRender, xrLocateViews at the
// predicted display time. Returns false when no frame was begun: the session
// is not running, or the runtime failed the wait or begin. When it returns
// true, vr_xr_frame_end() must follow. Updates `frame` and `frame_dt`.
bool vr_xr_frame_begin(vr_xr_t *xr);

// xrEndFrame with OPAQUE blend. With shouldRender false (standby) no layers
// are submitted, unless config.force_render is set.
bool vr_xr_frame_end(vr_xr_t *xr, const XrCompositionLayerBaseHeader *const *layers, uint32_t layer_count);

// The sim advances: the session runs, shouldRender is true and the app has focus.
bool vr_xr_sim_active(const vr_xr_t *xr);

// Where the head is, in LOCAL space, at the frame's predicted display time.
bool vr_xr_locate_head(vr_xr_t *xr, vr_pose_t *head);

// Layers for vr_xr_frame_end(), in LOCAL space.
void vr_xr_quad_layer(const vr_xr_t *xr, XrCompositionLayerQuad *layer, const vr_swapchain_t *sc, const vr_pose_t *pose, float width_m);
void vr_xr_projection_layer(const vr_xr_t *xr, XrCompositionLayerProjection *layer, XrCompositionLayerProjectionView views[2]);

const char *vr_xr_state_name(XrSessionState state);

#endif
