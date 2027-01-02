/* engine.c
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#include "engine.h"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#define EGL_NO_PLATFORM_SPECIFIC_TYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <stdatomic.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <errno.h>

#include <ft2build.h>
#include FT_FREETYPE_H

struct engine_view
{
    struct rect area;
    struct dim win;
    struct dim viewport;
    struct engine_scale scale;
};

static GLFWwindow *engine_window(void);
static struct dim engine_win_dim(void);
static struct engine_view engine_view_push(struct engine_view next);
static void engine_view_pop(struct engine_view prev);
static void window_close(void);
static void headless_close(void);
static struct str engine_headless_drm_node(void);

#include "engine/glad/gl.c"
#include "engine/threads.c"
#include "engine/events.c"
#include "engine/perf.c"
#include "engine/perf_hw.c"
#include "engine/perf_rec.c"
#include "engine/shaders.c"
#include "engine/textures.c"
#include "engine/atlas.c"
#include "engine/fonts.c"
#include "engine/fonts_sys.c"
#include "engine/icons_db.c"
#include "engine/icons.c"
#include "engine/render.c"
#include "engine/render_flush.c"
#include "engine/render_prim.c"
#include "engine/render_mesh.c"
#include "engine/render_text.c"
#include "engine/render_target.c"
#include "engine/light.c"
#include "engine/light_gl.c"
#include "engine/light_gl_passes.c"
#include "engine/light_submit.c"
#include "engine/light_cull.c"
#include "engine/light_cache.c"
#include "engine/light_cache_gl.c"
#include "engine/light_cache_solve.c"
#include "engine/engine.c"
#include "engine/window_cfg.c"
#include "engine/window.c"
#include "engine/headless.c"
