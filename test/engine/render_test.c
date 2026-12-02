/* render_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static float render_check_ndc_x(unit x, struct rect area)
{
    return (float) ((((double) x - (double) area.x) * 2.0) / (double) area.w - 1.0);
}

static float render_check_ndc_y(unit y, struct rect area)
{
    return (float) -((((double) y - (double) area.y) * 2.0) / (double) area.h - 1.0);
}

static void render_check_clip_state(
        struct test_loc loc, bool exp_active, size_t exp_depth, struct rect exp_clip)
{
    test_scope_push(loc, "exp_active=%d exp_depth=%zu", exp_active, exp_depth);
    struct rect got = {0};
    expect_eq(render_clip_active(&got), exp_active);
    expect_eq(render.clip.len, exp_depth);
    if (exp_active) {
        expect_eq(got.x, exp_clip.x);
        expect_eq(got.y, exp_clip.y);
        expect_eq(got.w, exp_clip.w);
        expect_eq(got.h, exp_clip.h);
    }
    test_scope_pop();
}

static void render_check_buffer_empty(
        struct test_loc loc, render_layer l, enum render_type type)
{
    test_scope_push(loc, "layer=%u type=%u", l, type);
    const struct render_buffer *buf = &render.buffer[l][type];
    expect_eq(buf->verts.len, 0U);
    expect_eq(buf->elems.len, 0U);
    expect_eq(buf->cmds.len, 0U);
    test_scope_pop();
}

static void render_check_cmd(
        struct test_loc loc,
        const struct render_cmd *cmd,
        uint32_t offset,
        uint32_t count,
        bool has_clip,
        struct rect clip)
{
    test_scope_push(loc, "off=%u count=%u has_clip=%d", offset, count, has_clip);
    expect_eq(cmd->offset, offset);
    expect_eq(cmd->count, count);
    expect_eq(cmd->has_clip, has_clip);
    if (has_clip)
        expect(rect_eq(cmd->clip, clip));
    test_scope_pop();
}

static void render_check_scissor(
        struct test_loc loc,
        struct dim win,
        struct dim viewport,
        struct engine_scale scale,
        struct rect clip,
        const int32_t exp[4])
{
    test_scope_push(loc, "scale=(%.1f,%.1f) clip=(%ld,%ld,%ld,%ld)",
            scale.x, scale.y, clip.x, clip.y, clip.w, clip.h);
    test_set_window(win, viewport, scale);
    int32_t sc[4] = {0};
    render_scissor_rect(clip, sc);
    expect_eq(sc[0], exp[0]);
    expect_eq(sc[1], exp[1]);
    expect_eq(sc[2], exp[2]);
    expect_eq(sc[3], exp[3]);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_render_layer_stack(void)
{
    engine_test_begin();

    expect_eq(render.layers.top, 0);
    expect_eq(render.layers.len, 0);

    render_layer l0 = render_layer_push(3);
    expect_eq(l0, 0);
    expect_eq(render.layers.top, 3);
    expect_eq(render.layers.len, 1);

    render_layer l1 = render_layer_push(2);
    expect_eq(l1, 3);
    expect_eq(render.layers.top, 5);
    expect_eq(render.layers.len, 2);

    render_layer_pop();
    expect_eq(render.layers.top, 3);
    expect_eq(render.layers.len, 1);

    // max is still 5 while top is 3: push_max returns 5 and sets top to 6.
    render_layer ov = render_layer_push_max();
    expect_eq(ov, 5);
    expect_eq(render.layers.top, 6);
    expect_eq(render.layers.len, 2);

    render_layer_pop();
    render_layer_pop();
    expect_eq(render.layers.top, 0);
    expect_eq(render.layers.len, 0);

    // render_clear() resets max as well as top/depth.
    (void) render_layer_push(4);
    render_clear();
    expect_eq(render.layers.top, 0);
    expect_eq(render.layers.len, 0);
    expect_eq(render_layer_push_max(), 0);
    expect_eq(render.layers.top, 1);
    render_layer_pop();

    engine_test_end();
}

static void t_render_clip_stack_and_intersection(void)
{
    engine_test_begin();

    render_check_clip_state(test_loc_here(), false, 0, rect_nil());

    // Negative dimensions clamp to zero.
    render_clip_push(make_rect(10, 20, -5, -8));
    render_check_clip_state(test_loc_here(), true, 1, make_rect(10, 20, 0, 0));
    render_clip_pop();

    render_clip_push(make_rect(10, 20, 100, 80));
    render_check_clip_state(test_loc_here(), true, 1, make_rect(10, 20, 100, 80));

    // Overlapping nested clip intersects cleanly.
    render_clip_push(make_rect(50, 40, 100, 100));
    render_check_clip_state(test_loc_here(), true, 2, make_rect(50, 40, 60, 60));

    // Disjoint nested clip clamps to empty rect without negative sizes.
    render_clip_push(make_rect(200, 200, 30, 30));
    struct rect disjoint = {0};
    expect(render_clip_active(&disjoint));
    expect_eq(render.clip.len, 3);
    expect_eq(disjoint.w, 0);
    expect_eq(disjoint.h, 0);

    render_clip_pop();
    render_check_clip_state(test_loc_here(), true, 2, make_rect(50, 40, 60, 60));

    render_clip_pop();
    render_check_clip_state(test_loc_here(), true, 1, make_rect(10, 20, 100, 80));

    render_clip_pop();
    render_check_clip_state(test_loc_here(), false, 0, rect_nil());

    engine_test_end();
}

static void t_render_prim_lines(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(2);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);

    render_line(base, red, (struct line) { make_pos(0, 0), make_pos(100, 50) });
    render_line_gradient(base, red, make_pos(10, 10), blue, make_pos(20, 20));
    require(expect_eq(render.buffer[base][render_type_prim_line].verts.len, 4));
    expect_eq(render.buffer[base][render_type_prim_line].elems.len, 4);

    const struct vertex_prim *line_v = render.buffer[base][render_type_prim_line].verts.data.prim;
    expect_near(line_v[2].fg[0], 1.0, 1e-4);
    expect_near(line_v[2].fg[2], 0.0, 1e-4);
    expect_near(line_v[3].fg[0], 0.0, 1e-4);
    expect_near(line_v[3].fg[2], 1.0, 1e-4);

    render_rect_line(base + 1, red, make_rect(10, 20, 30, 40));
    expect_eq(render.buffer[base + 1][render_type_prim_line].verts.len, 4);
    expect_eq(render.buffer[base + 1][render_type_prim_line].elems.len, 8);

    render_layer_pop();
    render_draw();
    render_clear();

    render_check_buffer_empty(test_loc_here(), base, render_type_prim_line);
    render_check_buffer_empty(test_loc_here(), base + 1, render_type_prim_line);

    engine_test_end();
}

static void t_render_prim_tris(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(3);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);

    render_triangle(base, blue, (struct triangle) {
            make_pos(0, 0), make_pos(10, 0), make_pos(0, 10),
    });
    expect_eq(render.buffer[base][render_type_prim_tri].verts.len, 3);
    expect_eq(render.buffer[base][render_type_prim_tri].elems.len, 3);

    render_rect_fill(base + 1, red, make_rect(10, 10, 50, 20));
    expect_eq(render.buffer[base + 1][render_type_prim_tri].verts.len, 4);
    expect_eq(render.buffer[base + 1][render_type_prim_tri].elems.len, 6);

    // Zero or negative fill rect dimensions emit nothing.
    render_rect_fill(base + 2, red, make_rect(10, 10, 0, 20));
    render_rect_fill(base + 2, red, make_rect(10, 10, 20, -5));
    render_check_buffer_empty(test_loc_here(), base + 2, render_type_prim_tri);

    render_layer_pop();
    render_draw();
    render_clear();

    render_check_buffer_empty(test_loc_here(), base, render_type_prim_tri);
    render_check_buffer_empty(test_loc_here(), base + 1, render_type_prim_tri);

    engine_test_end();
}

static void t_render_prim_circles(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(1);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);

    render_circle_line(base, red, make_pos(200, 200), 40, 3);
    expect_eq(render.buffer[base][render_type_prim_line].verts.len, 12);
    expect_eq(render.buffer[base][render_type_prim_line].elems.len, 24);

    render_circle_fill(base, red, blue, make_pos(200, 200), 40, 3);
    expect_eq(render.buffer[base][render_type_prim_tri].verts.len, 13);
    expect_eq(render.buffer[base][render_type_prim_tri].elems.len, 36);

    render_layer_pop();
    render_draw();
    render_clear();

    render_check_buffer_empty(test_loc_here(), base, render_type_prim_line);
    render_check_buffer_empty(test_loc_here(), base, render_type_prim_tri);

    engine_test_end();
}

static void t_render_cmd_coalescing_and_clip(void)
{
    engine_test_begin();

    const struct rgba white = make_rgba(255, 255, 255, 255);
    const struct font_spec f = make_font(font_face_ui, 16);
    render_layer l = render_layer_push(1);

    // Consecutive unclipped draws coalesce into a single draw command.
    render_rect_line(l, white, make_rect(10, 10, 40, 20));
    render_line(l, white, (struct line) { make_pos(0, 0), make_pos(20, 20) });
    expect_eq(render.buffer[l][render_type_prim_line].elems.len, 10);
    require(expect_eq(render.buffer[l][render_type_prim_line].cmds.len, 1));
    render_check_cmd(
            test_loc_here(), &render.buffer[l][render_type_prim_line].cmds.v[0],
            0, 10, false, rect_nil());

    // Clipping splits commands for lines, tris, and text; identical clip coalesces.
    const struct rect c1 = make_rect(20, 30, 100, 60);
    const struct rect c2 = make_rect(40, 40, 50, 30);
    render_clip_push(c1);
    render_rect_line(l, white, make_rect(0, 0, 200, 200));
    render_rect_fill(l, white, make_rect(0, 0, 200, 200));
    render_circle_fill(l, white, white, make_pos(50, 50), 20, 2);
    render_text(l, f, white, make_pos(25, 35), str_lit("ab"));

    // Nested clip intersects c1 & c2 -> { 40, 40, 50, 30 } and starts a new cmd.
    render_clip_push(c2);
    render_rect_line(l, white, make_rect(35, 35, 80, 40));
    render_text(l, f, white, make_pos(45, 45), str_lit("c"));
    render_clip_pop();
    render_clip_pop();

    // Unclipped draw after pop starts a fresh unclipped cmd.
    render_rect_line(l, white, make_rect(0, 0, 10, 10));

    // Line buffer: [unclipped 10] [c1 8] [c2 8] [unclipped 8].
    require(expect_eq(render.buffer[l][render_type_prim_line].cmds.len, 4));
    const struct render_cmd *line_cmds = render.buffer[l][render_type_prim_line].cmds.v;
    render_check_cmd(test_loc_here(), &line_cmds[1], 10, 8, true, c1);
    render_check_cmd(test_loc_here(), &line_cmds[2], 18, 8, true, c2);
    render_check_cmd(test_loc_here(), &line_cmds[3], 26, 8, false, rect_nil());

    // Tri buffer: rect_fill (6) + circle_fill (24) coalesced under c1.
    require(expect_eq(render.buffer[l][render_type_prim_tri].cmds.len, 1));
    render_check_cmd(
            test_loc_here(), &render.buffer[l][render_type_prim_tri].cmds.v[0],
            0, 30, true, c1);

    // Font buffer: "ab" (12) under c1, "c" (6) under c2.
    require(expect_eq(render.buffer[l][render_type_font].cmds.len, 2));
    const struct render_cmd *font_cmds = render.buffer[l][render_type_font].cmds.v;
    render_check_cmd(test_loc_here(), &font_cmds[0], 0, 12, true, c1);
    render_check_cmd(test_loc_here(), &font_cmds[1], 12, 6, true, c2);

    render_layer_pop();
    render_clear();
    render_check_buffer_empty(test_loc_here(), l, render_type_prim_line);
    render_check_buffer_empty(test_loc_here(), l, render_type_prim_tri);
    render_check_buffer_empty(test_loc_here(), l, render_type_font);

    engine_test_end();
}

static void t_render_scissor_rect(void)
{
    engine_test_begin();

    // Verify top-down logical DIP -> bottom-up physical framebuffer scissor math.
    const struct rect sample = make_rect(10, 20, 100, 50);

    // 1x: 1280x800 area == viewport.
    render_check_scissor(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            sample, (const int32_t[]) { 10, 730, 100, 50 });

    // 2x HiDPI: 1280x800 logical DIP -> 2560x1600 physical pixels.
    render_check_scissor(
            test_loc_here(),
            make_dim(1280, 800), make_dim(2560, 1600), (struct engine_scale) { 2.0f, 2.0f },
            sample, (const int32_t[]) { 20, 1460, 200, 100 });

    // 1.5x fractional HiDPI: 1280x800 -> 1920x1200.
    render_check_scissor(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1920, 1200), (struct engine_scale) { 1.5f, 1.5f },
            sample, (const int32_t[]) { 15, 1095, 150, 75 });

    // Partially off-screen clips clamp safely to viewport bounds.
    render_check_scissor(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            make_rect(-10, -5, 30, 20), (const int32_t[]) { 0, 785, 20, 15 });

    // Completely off-screen or empty clips yield zero width/height.
    int32_t sc[4] = {0};
    render_scissor_rect(make_rect(2000, 0, 50, 50), sc);
    expect_eq(sc[2], 0);
    render_check_scissor(
            test_loc_here(),
            make_dim(1280, 800), make_dim(1280, 800), (struct engine_scale) { 1.0f, 1.0f },
            make_rect(10, 10, 0, 50), (const int32_t[]) { 0, 0, 0, 0 });

    engine_test_end();
}

static void t_render_text_raster(void)
{
    engine_test_begin();

    const struct rgba fg = make_rgba(255, 255, 255, 255);
    const struct rect area = engine_area();

    // Empty and whitespace-only strings emit 0 vertices.
    render_layer l = render_layer_push(2);
    const struct font_spec f_raster = make_font(font_face_mono, 16);
    render_text(l, f_raster, fg, make_pos(10, 10), str_nil());
    render_text(l, f_raster, fg, make_pos(10, 10), str_lit("  \n "));
    expect_eq(render.buffer[l][render_type_font].verts.len, 0);

    // "a b\nc" -> 3 visible glyphs = 12 vertices, 18 indices.
    render_text(l, f_raster, fg, make_pos(10, 10), str_lit("a b\nc"));
    require(expect_eq(render.buffer[l][render_type_font].verts.len, 12));
    expect_eq(render.buffer[l][render_type_font].elems.len, 18);

    const struct vertex_font *fv0 = render.buffer[l][render_type_font].verts.data.font;
    expect_lt(fv0[8].pos[1], fv0[0].pos[1]);

    // Real FreeType raster glyph UVs & sdf={0, 0}.
    render_text_a(l + 1, f_raster, fg, make_pos(100, 100), area, str_lit("M"));
    require(expect_eq(render.buffer[l + 1][render_type_font].verts.len, 4));

    const struct vertex_font *fv1 = render.buffer[l + 1][render_type_font].verts.data.font;
    expect_near(fv1[0].sdf[0], 0.0, 1e-4);
    expect_near(fv1[0].sdf[1], 0.0, 1e-4);
    expect_lt(fv1[0].uv[0], fv1[3].uv[0]);
    expect_lt(fv1[0].uv[1], fv1[3].uv[1]);

    render_layer_pop();
    render_clear();
    render_check_buffer_empty(test_loc_here(), l, render_type_font);
    render_check_buffer_empty(test_loc_here(), l + 1, render_type_font);

    engine_test_end();
}

static void t_render_text_halo(void)
{
    engine_test_begin();

    const struct rgba fg = make_rgba(255, 255, 255, 255);
    const struct rgba halo = make_rgba(255, 0, 0, 255);
    const struct rect area = engine_area();

    render_layer l = render_layer_push(1);
    const struct font_spec f_sdf = make_font_sdf(font_face_mono, 32);

    // SDF halo mode emits sdf = {1.0, halo_dist > 0} and halo RGBA.
    render_text_halo_a(
            l, f_sdf, fg, halo, 4.0f, make_pos(200, 200), area, str_lit("A"));
    require(expect_eq(render.buffer[l][render_type_font].verts.len, 4));

    const struct vertex_font *fv = render.buffer[l][render_type_font].verts.data.font;
    expect_near(fv[0].sdf[0], 1.0, 1e-4);
    expect_gt(fv[0].sdf[1], 0.0);
    expect_le(fv[0].sdf[1], 0.4501);
    expect_near(fv[0].halo[0], 1.0, 1e-4);
    expect_near(fv[0].halo[1], 0.0, 1e-4);

    // SDF with halo_px <= 0 or rgba_nil() halo emits sdf = {1.0, 0.0}.
    render_text_halo_a(
            l, f_sdf, fg, halo, 0.0f, make_pos(200, 200), area, str_lit("A"));
    render_text_halo_a(
            l, f_sdf, fg, halo, -2.0f, make_pos(200, 200), area, str_lit("A"));
    render_text_halo_a(
            l, f_sdf, fg, rgba_nil(), 4.0f, make_pos(200, 200), area, str_lit("A"));
    require(expect_eq(render.buffer[l][render_type_font].verts.len, 16));
    fv = render.buffer[l][render_type_font].verts.data.font;
    for (size_t q = 1; q <= 3; ++q) {
        expect_near(fv[q * 4].sdf[0], 1.0, 1e-4);
        expect_near(fv[q * 4].sdf[1], 0.0, 1e-4);
    }

    render_layer_pop();
    render_clear();
    render_check_buffer_empty(test_loc_here(), l, render_type_font);

    engine_test_end();
}

static void t_render_large_coord_projection(void)
{
    engine_test_begin();

    const unit mid = (unit) 1 << 31;
    const struct rect area = make_rect(mid, mid, 1000, 1000);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_layer l = render_layer_push(2);

    render_rect_fill_a(l, white, make_rect(mid + 250, mid + 500, 250, 250), area);
    require(expect_eq(render.buffer[l][render_type_prim_tri].verts.len, 4));

    const struct vertex_prim *tri_v = render.buffer[l][render_type_prim_tri].verts.data.prim;
    expect_near(tri_v[0].pos[0], render_check_ndc_x(mid + 250, area), 1e-5);
    expect_near(tri_v[0].pos[1], render_check_ndc_y(mid + 500, area), 1e-5);
    expect_near(tri_v[3].pos[0], render_check_ndc_x(mid + 500, area), 1e-5);
    expect_near(tri_v[3].pos[1], render_check_ndc_y(mid + 750, area), 1e-5);

    render_line_a(
            l + 1, white,
            (struct line) { make_pos(mid + 100, mid + 200), make_pos(mid + 900, mid + 800) },
            area);
    require(expect_eq(render.buffer[l + 1][render_type_prim_line].verts.len, 2));

    const struct vertex_prim *line_v = render.buffer[l + 1][render_type_prim_line].verts.data.prim;
    expect_near(line_v[0].pos[0], render_check_ndc_x(mid + 100, area), 1e-5);
    expect_near(line_v[0].pos[1], render_check_ndc_y(mid + 200, area), 1e-5);
    expect_near(line_v[1].pos[0], render_check_ndc_x(mid + 900, area), 1e-5);
    expect_near(line_v[1].pos[1], render_check_ndc_y(mid + 800, area), 1e-5);

    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void t_render_unbalanced_stack_diagnostics(void)
{
    engine_test_begin();

    test_stderr_clear();
    (void) render_layer_push(1);
    render_clip_push(make_rect(0, 0, 100, 100));
    render_draw();

    char buf[512] = {0};
    size_t n = test_stderr_read(buf, sizeof(buf));
    expect_gt(n, 0);
    expect_not_null(strstr(buf, "unbalanced layer stack: 1"));
    expect_not_null(strstr(buf, "unbalanced clip stack: 1"));

    render_clip_pop();
    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void t_render_buffer_growth_and_clip_realloc(void)
{
    engine_test_begin();

    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_layer l = render_layer_push(1);
    struct render_buffer *buf = &render.buffer[l][render_type_prim_tri];

    // 36 distinct clip-state draws emit 36 cmds (> 8), 144 vertices (> 128), and 216 indices.
    for (unit i = 0; i < 36; ++i) {
        render_clip_push(make_rect(i, 0, 100, 100));
        render_rect_fill(l, white, make_rect(i, 0, 20, 20));
        render_clip_pop();
    }

    expect_eq(buf->verts.len, 144U);
    expect_eq(buf->verts.cap, 256U);
    expect_eq(buf->elems.len, 216U);
    expect_ge(buf->elems.cap, 216U);
    require(expect_eq(buf->cmds.len, 36U));
    expect_eq(buf->cmds.cap, 64U);

    for (size_t i = 0; i < 36; ++i) {
        expect_eq(buf->cmds.v[i].offset, (uint32_t) (i * 6));
        expect_eq(buf->cmds.v[i].count, 6U);
        expect(buf->cmds.v[i].has_clip);
        expect(rect_eq(buf->cmds.v[i].clip, make_rect((unit) i, 0, 100, 100)));
    }

    render_layer_pop();
    render_draw();
    render_clear();
    expect_eq(buf->verts.len, 0U);
    expect_eq(buf->elems.len, 0U);
    expect_eq(buf->cmds.len, 0U);

    engine_test_end();
}

static void t_render_tex_quads_and_batching(void)
{
    engine_test_begin();

    const struct rgba tint = make_rgba(255, 128, 64, 255);
    const struct rect area = make_rect(0, 0, 100, 100);
    render_layer l = render_layer_push(2);
    struct render_buffer *buf = &render.buffer[l][render_type_tex];

    // Zero or negative dst dimensions emit nothing.
    render_tex(l, 7, tint, make_rect(0, 0, 0, 20), uv_top_down());
    render_tex(l, 7, tint, make_rect(0, 0, 20, -4), uv_fbo());
    render_check_buffer_empty(test_loc_here(), l, render_type_tex);

    // Consecutive quads with the same texture and clip coalesce into one cmd.
    render_tex_a(l, 10, tint, make_rect(0, 0, 50, 50), uv_top_down(), area);
    render_tex_a(l, 10, rgba_white(), make_rect(50, 0, 50, 50), uv_fbo(), area);

    // Switching texture splits the draw command even without a clip change.
    render_tex_a(l, 20, rgba_white(), make_rect(0, 50, 50, 50), uv_top_down(), area);

    // Same texture under a clip also splits the draw command.
    const struct rect clip = make_rect(10, 10, 40, 40);
    render_clip_push(clip);
    render_tex_a(l, 20, rgba_white(), make_rect(50, 50, 50, 50), uv_fbo(), area);
    render_clip_pop();

    require(expect_eq(buf->verts.len, 16U));
    expect_eq(buf->elems.len, 24U);
    require(expect_eq(buf->cmds.len, 3U));

    render_check_cmd(test_loc_here(), &buf->cmds.v[0], 0, 12, false, rect_nil());
    expect_eq(buf->cmds.v[0].texture, 10U);
    render_check_cmd(test_loc_here(), &buf->cmds.v[1], 12, 6, false, rect_nil());
    expect_eq(buf->cmds.v[1].texture, 20U);
    render_check_cmd(test_loc_here(), &buf->cmds.v[2], 18, 6, true, clip);
    expect_eq(buf->cmds.v[2].texture, 20U);

    // Verify top-down vs FBO UVs and vertex projection/tint.
    const struct vertex_tex *v = buf->verts.data.tex;
    // Quad 0: top-down (v0=0 at top, v1=1 at bottom)
    expect_near(v[0].pos[0], render_check_ndc_x(0, area), 1e-5);
    expect_near(v[0].pos[1], render_check_ndc_y(0, area), 1e-5);
    expect_near(v[0].fg[0], 1.0, 1e-4);
    expect_near(v[0].fg[1], 128.0 / 255.0, 1e-4);
    expect_near(v[0].tex[0], 0.0, 1e-5);
    expect_near(v[0].tex[1], 0.0, 1e-5);
    expect_near(v[3].tex[0], 1.0, 1e-5);
    expect_near(v[3].tex[1], 1.0, 1e-5);

    // Quad 1: FBO (v0=1 at top, v1=0 at bottom)
    expect_near(v[4].tex[0], 0.0, 1e-5);
    expect_near(v[4].tex[1], 1.0, 1e-5);
    expect_near(v[7].tex[0], 1.0, 1e-5);
    expect_near(v[7].tex[1], 0.0, 1e-5);

    render_layer_pop();
    render_draw();
    render_clear();
    render_check_buffer_empty(test_loc_here(), l, render_type_tex);

    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case render_tests[] = {
    test_case(render_layer_stack),
    test_case(render_clip_stack_and_intersection),
    test_case(render_prim_lines),
    test_case(render_prim_tris),
    test_case(render_prim_circles),
    test_case(render_cmd_coalescing_and_clip),
    test_case(render_scissor_rect),
    test_case(render_text_raster),
    test_case(render_text_halo),
    test_case(render_large_coord_projection),
    test_case(render_unbalanced_stack_diagnostics),
    test_case(render_buffer_growth_and_clip_realloc),
    test_case(render_tex_quads_and_batching),
};
