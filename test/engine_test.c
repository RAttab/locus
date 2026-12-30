/* engine_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

#include "test.h"

// White-box unity include strictly limited to engine so tests can inspect
// static renderer/event/loop state without polluting production headers.
#include "engine.c"

#include <float.h>
#include <math.h>
#include <sched.h>
#include <sys/stat.h>


// -----------------------------------------------------------------------------
// shared helpers
// -----------------------------------------------------------------------------

static void engine_test_begin(void)
{
    engine_test_init(make_rect(0, 0, 1280, 800));
    ev_inject_reset();
}

static void engine_test_end(void)
{
    ev_inject_reset();
    engine_test_close();
}

static void test_set_window(
        struct dim win_dim, struct dim viewport, struct engine_scale scale)
{
    assert(engine.init && !engine.window);
    engine_apply_metrics(win_dim, viewport, scale);
}

static bool test_take_redraw(void)
{
    return atomic_exchange_explicit(&engine.wake.redraw, false, memory_order_acq_rel);
}

static void engine_check_px(
        struct test_loc loc,
        const struct image *img,
        uint32_t x,
        uint32_t y,
        struct rgba exp,
        int tol)
{
    test_scope_push(loc, "px=(%u,%u) exp=(%u,%u,%u,%u) tol=%d",
            x, y, exp.r, exp.g, exp.b, exp.a, tol);
    struct rgba got = *image_at((struct image *) img, x, y);
    expect_le(abs((int) got.r - (int) exp.r), tol);
    expect_le(abs((int) got.g - (int) exp.g), tol);
    expect_le(abs((int) got.b - (int) exp.b), tol);
    expect_le(abs((int) got.a - (int) exp.a), tol);
    test_scope_pop();
}

static void engine_check_tex_params(
        struct test_loc loc,
        uint32_t tex,
        GLint exp_fmt,
        GLint exp_levels,
        GLint exp_wrap_x,
        GLint exp_wrap_y,
        GLint exp_min,
        GLint exp_mag)
{
    test_scope_push(loc, "tex=%u fmt=0x%x levels=%d", tex, (unsigned) exp_fmt, exp_levels);
    expect_ne(tex, 0U);
    expect(glIsTexture(tex) == GL_TRUE);

    GLint fmt = 0, levels = 0, wrap_s = 0, wrap_t = 0, min_f = 0, mag_f = 0;
    glGetTextureLevelParameteriv(tex, 0, GL_TEXTURE_INTERNAL_FORMAT, &fmt);
    glGetTextureParameteriv(tex, GL_TEXTURE_IMMUTABLE_LEVELS, &levels);
    glGetTextureParameteriv(tex, GL_TEXTURE_WRAP_S, &wrap_s);
    glGetTextureParameteriv(tex, GL_TEXTURE_WRAP_T, &wrap_t);
    glGetTextureParameteriv(tex, GL_TEXTURE_MIN_FILTER, &min_f);
    glGetTextureParameteriv(tex, GL_TEXTURE_MAG_FILTER, &mag_f);

    expect_eq(fmt, exp_fmt);
    expect_eq(levels, exp_levels);
    expect_eq(wrap_s, exp_wrap_x);
    expect_eq(wrap_t, exp_wrap_y);
    expect_eq(min_f, exp_min);
    expect_eq(mag_f, exp_mag);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// suites
// -----------------------------------------------------------------------------

#include "engine/atlas_test.c"
#include "engine/events_test.c"
#include "engine/fonts_test.c"
#include "engine/fonts_sys_test.c"
#include "engine/headless_test.c"
#include "engine/icons_test.c"
#include "engine/light_oracle.c"
#include "engine/light_oracle_test.c"
#include "engine/light_oracle_deep_test.c"
#include "engine/light_test.c"
#include "engine/perf_test.c"
#include "engine/render_test.c"
#include "engine/textures_test.c"
#include "engine/threads_test.c"
#include "engine/types_test.c"
#include "engine/window_cfg_test.c"


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

int main(int argc, char **argv)
{
    static const struct test_suite suites[] = {
        test_suite(atlas),
        test_suite(events),
        test_suite(fonts),
        test_suite(fonts_sys),
        test_suite(headless),
        test_suite(icons),
        test_suite(light_oracle),
        test_opt_in_suite(light_oracle_deep),
        test_suite(light),
        test_suite(perf),
        test_suite(render),
        test_suite(textures),
        test_suite(threads),
        test_suite(types),
        test_suite(window_cfg),
    };

    return test_main(argc, argv, suites, array_len(suites));
}
