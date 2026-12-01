/* engine.c
   Remi Attab (remi.attab@gmail.com), 23 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/

#include "engine.h"
#include "editor.h"
#include "ux.h"

#include <glad/gl.h>
#include <GLFW/glfw3.h>

#include <stdatomic.h>
#include <sys/stat.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>

#include <ft2build.h>
#include FT_FREETYPE_H

static GLFWwindow *engine_window(void);
static struct dim engine_win_dim(void);

#include "engine/glad/gl.c"
#include "engine/threads.c"
#include "engine/events.c"
#include "engine/shaders.c"
#include "engine/textures.c"
#include "engine/fonts.c"
#include "engine/render.c"
#include "engine/engine.c"
