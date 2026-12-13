// Embedded Interactive Visual Model Editor for ClickGUI (Player ESP & Chams).
// Silently fetches the local player's Minecraft IGN + Mojang skin (Slim 3px / Classic 4px),
// renders a fixed front-facing 3D player model directly inside the main ClickGUI right panel,
// and provides direct-on-model click, drag, right-click, wheel, and anchored micro-popover editing.
#pragma once

struct GuiState;

#ifdef __cplusplus
extern "C" {
#endif

// Called once per frame on the MC client/render thread to silently detect the local player's IGN.
void gui_preview_tick_ign(void *jvm, void *minecraft, void *local_player);

// Returns true when (cat, mod) uses the embedded interactive visual editor in the main right pane.
bool gui_preview_is_embedded_module(unsigned cat, void *mod);

// Renders the embedded interactive visual model editor directly inside the main ClickGUI right panel.
void gui_preview_draw_embedded(GuiState *gui, void *window, void *mgr, void *mod,
                               float x, float y, float w, float h, float dt, float wheel);

// Renders any active anchored micro-popover outside groupbox clips (called from ins_render_floating_overlays).
void gui_preview_render_overlay(GuiState *gui, void *window, float screen_w, float screen_h);

// True while a floating micro-popover is open and should block background widget hits.
bool gui_preview_popover_blocking(void);

// Close any open micro-popover (called on tab switch, module switch, or ClickGUI close).
void gui_preview_close_popover(void);

// Release GL FBOs, textures, shaders, and NanoVG image handles (MUST run on GL thread during unhook).
void gui_preview_gl_shutdown(void *nvg);

// Abort any in-flight WinHTTP skin query and join the background worker thread before DLL unload.
void gui_preview_worker_shutdown(void);

#ifdef __cplusplus
}
#endif
