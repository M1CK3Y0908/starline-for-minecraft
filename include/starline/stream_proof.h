// Stream Proof (OBS Bypass) subsystem — offscreen transparent FBO + same-process
// WDA_EXCLUDEFROMCAPTURE transparent click-through OpenGL overlay window.
//
// Architecture:
//   - Environment modules (cat == 5: Ambience, Fullbright, Custom Fog, Kill Effects)
//     continue rendering directly into Minecraft's native framebuffer -> visible in OBS.
//   - All other 3D/2D visual modules (cat != 5) render into an offscreen RGBA8+DEPTH24
//     FBO cleared to transparent (0,0,0,0) with premultiplied-alpha-preserving blending.
//   - NanoVG HUD (ClickGUI, IRC, Mod Overlay, Notifications) already renders into its
//     own offscreen premultiplied-alpha FBO (frame_render_target->fb->texture).
//   - At frame presentation, both textures are GPU-composited via wglShareLists onto a
//     click-through DWM transparent overlay window marked WDA_EXCLUDEFROMCAPTURE (0x11).
#pragma once
#include "starline/win32.h"

#ifndef TOGGLE_SETTING_DEFINED
#define TOGGLE_SETTING_DEFINED
struct ToggleSetting {
    char padding_00[0x10];
    const char *label;
    unsigned char value;
    unsigned char saved;
    char padding_1a[6];
};
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Persistent UI settings (displayed in config -> menu settings, registered in gui_register)
extern ToggleSetting stream_proof_enabled_setting;
extern ToggleSetting stream_proof_mute_audio_setting;
extern ToggleSetting stream_proof_borderless_setting;

// True when Stream Proof is enabled AND overlay + WDA_EXCLUDEFROMCAPTURE + shared GL context are active.
bool StreamProof_IsActive(void);

// True when Stream Proof is toggled on in settings (even before first sync).
bool StreamProof_IsEnabled(void);

// True when Stream Proof is active and alert audio muting is enabled.
bool StreamProof_ShouldMuteAudio(void);

// True when Stream Proof is active and F11 borderless fullscreen interception is enabled.
bool StreamProof_ShouldInterceptF11(void);

// Toggle borderless fullscreen on the Minecraft window (prevents exclusive fullscreen from covering overlay).
void StreamProof_ToggleBorderless(HWND mc_hwnd);

// Ensure overlay window + shared GL context are created/synced (or torn down when disabled).
// Call on the render thread (with MC's GL context current) BEFORE deciding whether to draw HUD on MC.
void StreamProof_SyncAndEnsureReady(int display_w, int display_h);

// Bind/unbind the offscreen transparent 3D/2D ESP FBO during render_world_events.
// Returns true if FBO is bound and caller should dispatch non-env 3D/2D events, then call EndWorldPass.
bool StreamProof_BeginWorldPass(int width, int height);
void StreamProof_EndWorldPass(void);

// Composite 3D/2D ESP FBO texture + NanoVG HUD FBO texture onto the WDA_EXCLUDEFROMCAPTURE overlay window.
// Safe to call every frame at the end of hook_update_display (no-op when Stream Proof is off).
void StreamProof_Present(unsigned int hud_gl_tex, int display_w, int display_h);

// Tear down FBO, shared GL context, overlay window, window class, and restore borderless state on DLL unload.
void StreamProof_Shutdown(void);

// Exported from input.cpp
HWND starline_get_game_hwnd(void);

#ifdef __cplusplus
}
#endif
