// What the portable client code needs from the operating system (implemented in src/platform/<os>/).
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// ---- implemented by the platform layer ----
void *starline_gl_get_proc(const char *name);        // OpenGL entry point by name (needs a current context)
void starline_log_write(const char *line);            // one line of diagnostics (stderr / debug output), no newline
// ---- implemented by the client (src/engine/protected/init.cpp), called by the platform layer ----
int starline_setup(void *self);                       // start-up; runs on its own thread. 0 = ok, else an error code
int starline_teardown(void);                          // frees everything starline_setup built; 0 = hooks still live, keep the DLL loaded
void starline_logf(const char *fmt, ...);             // printf-style diagnostics via starline_log_write
#ifdef __cplusplus
}
#endif
