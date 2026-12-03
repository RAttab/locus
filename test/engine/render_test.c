/* render_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void render_check_clip_state(
        struct test_loc loc, bool exp_active, size_t exp_depth, struct rect exp_clip)
{
    test_scope_push(loc, "exp_active=%d exp_depth=%zu", exp_active, exp_depth);
    struct rect got = {0};
    expect_eq(render_clip_active(&got), exp_active);
    expect_eq(render_active_pass()->clip.len, exp_depth);
    if (exp_active) {
        expect_eq(got.x, exp_clip.x);
        expect_eq(got.y, exp_clip.y);
        expect_eq(got.w, exp_clip.w);
        expect_eq(got.h, exp_clip.h);
    }
    test_scope_pop();
}

static void render_check_layer_empty(struct test_loc loc, render_layer l)
{
    test_scope_push(loc, "layer=%u", l);
    const struct render_layer_buf *buf = &render_active_pass()->buf[l];
    expect_eq(buf->quads.len, 0U);
    expect_eq(buf->verts.len, 0U);
    expect_eq(buf->elems.len, 0U);
    expect_eq(buf->cmds.len, 0U);
    test_scope_pop();
}

static void render_check_cmd(
        struct test_loc loc,
        const struct render_cmd *cmd,
        enum render_cmd_kind kind,
        uint32_t offset,
        uint32_t count,
        bool has_clip,
        struct rect clip)
{
    test_scope_push(loc, "kind=%u off=%u count=%u has_clip=%d", kind, offset, count, has_clip);
    expect_eq(cmd->kind, kind);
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

static void render_check_px(
        struct test_loc loc,
        const struct image *img,
        uint32_t x,
        uint32_t y,
        struct rgba exp,
        int tol)
{
    test_scope_push(loc, "px=(%u,%u) exp=(%u,%u,%u,%u)", x, y, exp.r, exp.g, exp.b, exp.a);
    struct rgba got = *image_at((struct image *) img, x, y);
    expect_le(abs((int) got.r - (int) exp.r), tol);
    expect_le(abs((int) got.g - (int) exp.g), tol);
    expect_le(abs((int) got.b - (int) exp.b), tol);
    expect_le(abs((int) got.a - (int) exp.a), tol);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_render_layer_stack(void)
{
    engine_test_begin();

    struct render_pass *pass = render_active_pass();
    expect_eq(pass->layers.top, 0);
    expect_eq(pass->layers.len, 0);

    render_layer l0 = render_layer_push(3);
    expect_eq(l0, 0);
    expect_eq(pass->layers.top, 3);
    expect_eq(pass->layers.len, 1);

    render_layer l1 = render_layer_push(2);
    expect_eq(l1, 3);
    expect_eq(pass->layers.top, 5);
    expect_eq(pass->layers.len, 2);

    render_layer_pop();
    expect_eq(pass->layers.top, 3);
    expect_eq(pass->layers.len, 1);

    // max is still 5 while top is 3: push_max returns 5 and sets top to 6.
    render_layer ov = render_layer_push_max();
    expect_eq(ov, 5);
    expect_eq(pass->layers.top, 6);
    expect_eq(pass->layers.len, 2);

    render_layer_pop();
    render_layer_pop();
    expect_eq(pass->layers.top, 0);
    expect_eq(pass->layers.len, 0);

    // render_clear() resets max as well as top/depth.
    (void) render_layer_push(4);
    render_clear();
    expect_eq(pass->layers.top, 0);
    expect_eq(pass->layers.len, 0);
    expect_eq(render_layer_push_max(), 0);
    expect_eq(pass->layers.top, 1);
    render_layer_pop();

    // Reach layer 31 via render_layer_push_max() after max == 31, and via push(render_layer_cap).
    render_layer p31 = render_layer_push(render_layer_cap - 1);
    expect_eq(p31, 0);
    expect_eq(pass->layers.top, render_layer_cap - 1);
    render_layer_pop();

    render_layer ov31 = render_layer_push_max();
    expect_eq(ov31, render_layer_cap - 1);
    expect_eq(pass->layers.top, render_layer_cap);
    render_rect(ov31, make_rect(0, 0, 4, 4),
            (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    expect_eq(pass->layers.top, 0);

    render_layer full = render_layer_push(render_layer_cap);
    expect_eq(full, 0);
    expect_eq(pass->layers.top, render_layer_cap);
    render_rect(full + render_layer_cap - 1, make_rect(0, 0, 4, 4),
            (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    expect_eq(pass->layers.top, 0);

    for (render_layer i = 0; i < render_layer_cap; ++i)
        expect_eq(render_layer_push(1), i);
    expect_eq(pass->layers.len, (size_t) render_layer_cap);
    for (render_layer i = 0; i < render_layer_cap; ++i)
        render_layer_pop();
    expect_eq(pass->layers.len, 0U);
    render_clear();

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
    expect_eq(render_active_pass()->clip.len, 3);
    expect_eq(disjoint.w, 0);
    expect_eq(disjoint.h, 0);

    // Empty clip skips emitting quads/meshes altogether.
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(0, 0, 100, 100), (struct render_rect_opts) { .fill = rgba_white() });
    render_check_layer_empty(test_loc_here(), l);
    render_layer_pop();

    render_clip_pop();
    render_check_clip_state(test_loc_here(), true, 2, make_rect(50, 40, 60, 60));

    render_clip_pop();
    render_check_clip_state(test_loc_here(), true, 1, make_rect(10, 20, 100, 80));

    render_clip_pop();
    render_check_clip_state(test_loc_here(), false, 0, rect_nil());

    // Extreme 64-bit clip rects intersect without signed overflow.
    render_clip_push(make_rect(10, 20, 50, 50));
    render_clip_push(make_rect(0, 0, INT64_MAX, 100));
    render_check_clip_state(test_loc_here(), true, 2, make_rect(10, 20, 50, 50));
    render_clip_push(make_rect(INT64_MIN, 0, INT64_MAX, 100));
    render_check_clip_state(test_loc_here(), true, 3, make_rect(10, 20, 0, 50));
    render_clip_pop();
    render_clip_pop();
    render_clip_pop();

    engine_test_end();
}

static void t_render_prim_rects_and_lines(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(3);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);

    // Rect emits 1 quad with physical center, half-extents, radius, and stroke_px.
    render_rect(base, make_rect(10, 20, 50, 20), (struct render_rect_opts) {
        .fill = red,
        .stroke = blue,
        .stroke_width = 2.0f,
        .radius = 4.0f,
    });
    const struct render_layer_buf *b0 = &render_active_pass()->buf[base];
    require(expect_eq(b0->quads.len, 1U));
    expect_near(b0->quads.v[0].rect[0], 35.0, 1e-4);
    expect_near(b0->quads.v[0].rect[1], 30.0, 1e-4);
    expect_near(b0->quads.v[0].rect[2], 25.0, 1e-4);
    expect_near(b0->quads.v[0].rect[3], 10.0, 1e-4);
    expect_near(b0->quads.v[0].aux0[0], 4.0, 1e-4);
    expect_near(b0->quads.v[0].aux0[1], 2.0, 1e-4);
    expect_eq(b0->quads.v[0].meta[0], rgba_pack(red));
    expect_eq(b0->quads.v[0].meta[1], rgba_pack(blue));
    expect_eq(b0->quads.v[0].meta[2], (uint32_t) render_quad_rect);

    // Zero/negative rect dimensions emit nothing.
    render_rect(base + 2, make_rect(10, 10, 0, 20), (struct render_rect_opts) { .fill = red });
    render_rect(base + 2, make_rect(10, 10, 20, -5), (struct render_rect_opts) { .fill = red });
    render_check_layer_empty(test_loc_here(), base + 2);

    // Lines: solid defaults b_fg=a_fg; gradient stores distinct colors; round cap extends rect.z.
    render_line(base + 1, (struct line) { make_pos(0, 10), make_pos(100, 10) },
            (struct render_line_opts) { .a_fg = red, .width = 4.0f, .cap = render_cap_round });
    render_line(base + 1, (struct line) { make_pos(10, 10), make_pos(10, 30) },
            (struct render_line_opts) {
                .a_fg = red, .b_fg = blue, .width = 2.0f, .cap = render_cap_butt,
            });

    const struct render_layer_buf *b1 = &render_active_pass()->buf[base + 1];
    require(expect_eq(b1->quads.len, 2U));
    expect_near(b1->quads.v[0].rect[0], 50.0, 1e-4);
    expect_near(b1->quads.v[0].rect[1], 10.0, 1e-4);
    expect_near(b1->quads.v[0].rect[2], 52.0, 1e-4); // half_len (50) + half_w (2)
    expect_near(b1->quads.v[0].rect[3], 2.0, 1e-4);
    expect_near(b1->quads.v[0].aux0[0], 50.0, 1e-4);
    expect_near(b1->quads.v[0].aux0[1], 2.0, 1e-4);
    expect_eq(b1->quads.v[0].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[0].meta[1], rgba_pack(red));
    expect_eq(b1->quads.v[0].meta[2], (uint32_t) render_quad_line);
    expect_eq(b1->quads.v[0].meta[3], (uint32_t) render_cap_round);

    expect_near(b1->quads.v[1].rect[2], 10.0, 1e-4); // butt cap: no extension
    expect_near(b1->quads.v[1].aux1[0], 0.0, 1e-4);
    expect_near(b1->quads.v[1].aux1[1], 1.0, 1e-4);
    expect_eq(b1->quads.v[1].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[1].meta[1], rgba_pack(blue));
    expect_eq(b1->quads.v[1].meta[3], (uint32_t) render_cap_butt);

    render_layer_pop();
    render_draw();
    render_clear();

    render_check_layer_empty(test_loc_here(), base);
    render_check_layer_empty(test_loc_here(), base + 1);
    engine_test_end();
}

static void t_render_prim_circles(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(2);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    // Solid or 2-color gradient circle emits 1 quad.
    render_circle(base, make_pos(200, 200), 40.0, (struct render_circle_opts) {
        .center = red,
        .edge = blue,
    });
    const struct render_layer_buf *b0 = &render_active_pass()->buf[base];
    require(expect_eq(b0->quads.len, 1U));
    expect_eq(b0->quads.v[0].meta[0], rgba_pack(red));
    expect_eq(b0->quads.v[0].meta[1], rgba_pack(blue));
    expect_eq(b0->quads.v[0].meta[2], (uint32_t) render_quad_circle);

    // Gradient + stroke emits 1 quad with stroke packed in meta[3].
    render_circle(base + 1, make_pos(100, 100), 30.0, (struct render_circle_opts) {
        .center = red,
        .edge = blue,
        .stroke = white,
        .stroke_width = 3.0f,
    });
    // Falloff + stroke also emits 1 quad with stroke packed in meta[3].
    render_circle(base + 1, make_pos(150, 150), 20.0, (struct render_circle_opts) {
        .center = red,
        .falloff = 2.0f,
        .stroke = white,
        .stroke_width = 3.0f,
    });
    const struct render_layer_buf *b1 = &render_active_pass()->buf[base + 1];
    require(expect_eq(b1->quads.len, 2U));
    expect_eq(b1->quads.v[0].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[0].meta[1], rgba_pack(blue));
    expect_eq(b1->quads.v[0].meta[2], (uint32_t) render_quad_circle);
    expect_eq(b1->quads.v[0].meta[3], rgba_pack(white));
    expect_near(b1->quads.v[0].aux0[1], 3.0, 1e-4);

    expect_eq(b1->quads.v[1].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[1].meta[1], rgba_pack(rgba_nil()));
    expect_eq(b1->quads.v[1].meta[2], (uint32_t) render_quad_circle);
    expect_eq(b1->quads.v[1].meta[3], rgba_pack(white));
    expect_near(b1->quads.v[1].aux0[1], 3.0, 1e-4);
    expect_near(b1->quads.v[1].aux0[3], 2.0, 1e-4);

    // Degenerate radius emits nothing.
    render_circle(base + 1, make_pos(100, 100), 0.0, (struct render_circle_opts) { .center = red });
    render_circle(base + 1, make_pos(100, 100), -5.0, (struct render_circle_opts) { .center = red });
    expect_eq(b1->quads.len, 2U);

    render_layer_pop();
    render_clear();
    render_check_layer_empty(test_loc_here(), base);
    render_check_layer_empty(test_loc_here(), base + 1);
    engine_test_end();
}

static void t_render_cmd_coalescing_and_clip(void)
{
    engine_test_begin();

    const struct rgba white = make_rgba(255, 255, 255, 255);
    const struct font_spec f = make_font(font_face_ui, 16);
    render_layer l = render_layer_push(1);
    const struct render_layer_buf *buf = &render_active_pass()->buf[l];

    // Consecutive quad_prim draws coalesce regardless of shape (rect, line, circle).
    render_rect(l, make_rect(10, 10, 40, 20), (struct render_rect_opts) { .fill = white });
    render_line(l, (struct line) { make_pos(0, 0), make_pos(20, 20) },
            (struct render_line_opts) { .a_fg = white });
    render_circle(l, make_pos(50, 50), 10.0, (struct render_circle_opts) { .center = white });
    expect_eq(buf->quads.len, 3U);
    require(expect_eq(buf->cmds.len, 1U));
    render_check_cmd(
            test_loc_here(), &buf->cmds.v[0], render_cmd_quad_prim,
            0, 3, false, rect_nil());

    // Submission order is preserved within the layer: prim -> font -> prim under clip.
    const struct rect c1 = make_rect(20, 30, 100, 60);
    const struct rect c2 = make_rect(40, 40, 50, 30);
    render_clip_push(c1);
    render_rect(l, make_rect(0, 0, 200, 200), (struct render_rect_opts) { .fill = white });
    render_text(l, f, make_pos(25, 35), str_lit("ab"), (struct render_text_opts) { .fg = white });
    render_rect(l, make_rect(10, 10, 20, 20), (struct render_rect_opts) { .fill = white });

    // Nested clip intersects c1 & c2 -> { 40, 40, 50, 30 } and starts a new cmd.
    render_clip_push(c2);
    render_text(l, f, make_pos(45, 45), str_lit("c"), (struct render_text_opts) { .fg = white });
    render_clip_pop();
    render_clip_pop();

    // Unclipped draw after pop starts a fresh unclipped cmd.
    render_rect(l, make_rect(0, 0, 10, 10), (struct render_rect_opts) { .fill = white });

    require(expect_eq(buf->cmds.len, 6U));
    render_check_cmd(test_loc_here(), &buf->cmds.v[1], render_cmd_quad_prim, 3, 1, true, c1);
    render_check_cmd(test_loc_here(), &buf->cmds.v[2], render_cmd_quad_font, 4, 2, true, c1);
    render_check_cmd(test_loc_here(), &buf->cmds.v[3], render_cmd_quad_prim, 6, 1, true, c1);
    render_check_cmd(test_loc_here(), &buf->cmds.v[4], render_cmd_quad_font, 7, 1, true, c2);
    render_check_cmd(test_loc_here(), &buf->cmds.v[5], render_cmd_quad_prim, 8, 1, false, rect_nil());

    render_layer_pop();
    render_clear();
    render_check_layer_empty(test_loc_here(), l);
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

    // Non-zero engine_area origin is subtracted before scaling.
    struct engine_view prev = engine_view_push((struct engine_view) {
        .area = make_rect(100, 50, 1280, 800),
        .win = make_dim(1280, 800),
        .viewport = make_dim(2560, 1600),
        .scale = { 2.0f, 2.0f },
    });
    render_scissor_rect(make_rect(110, 70, 100, 50), sc);
    expect_eq(sc[0], 20);
    expect_eq(sc[1], 1460);
    expect_eq(sc[2], 200);
    expect_eq(sc[3], 100);
    engine_view_pop(prev);

    engine_test_end();
}

static void t_render_text_raster_and_rotation(void)
{
    engine_test_begin();

    const struct rgba fg = make_rgba(255, 255, 255, 255);
    const struct render_proj area = render_proj_rect(engine_area());

    // Empty and whitespace-only strings emit 0 quads.
    render_layer l = render_layer_push(3);
    const struct font_spec f_raster = make_font(font_face_mono, 16);
    render_text(l, f_raster, make_pos(10, 10), str_nil(), (struct render_text_opts) { .fg = fg });
    render_text(l, f_raster, make_pos(10, 10), str_lit("  \n "), (struct render_text_opts) { .fg = fg });
    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->buf[l].quads.len, 0U);

    // "a b\nc" -> 3 visible glyphs = 3 quads.
    render_text(l, f_raster, make_pos(10, 10), str_lit("a b\nc"), (struct render_text_opts) { .fg = fg });
    require(expect_eq(pass->buf[l].quads.len, 3U));
    expect_gt(pass->buf[l].quads.v[2].rect[1], pass->buf[l].quads.v[0].rect[1]); // newline increases Y

    // Real FreeType raster glyph UVs & aux1.zw={0, 0}.
    render_text(l + 1, f_raster, make_pos(100, 100), str_lit("M"),
            (struct render_text_opts) { .fg = fg, .area = area });
    require(expect_eq(pass->buf[l + 1].quads.len, 1U));

    const struct gpu_quad *q1 = &pass->buf[l + 1].quads.v[0];
    expect_near(q1->aux1[0], 1.0, 1e-4);
    expect_near(q1->aux1[1], 0.0, 1e-4);
    expect_near(q1->aux1[2], 0.0, 1e-4);
    expect_near(q1->aux1[3], 0.0, 1e-4);
    expect_lt(q1->aux0[0], q1->aux0[2]);
    expect_lt(q1->aux0[1], q1->aux0[3]);
    expect_eq(q1->meta[2], 0U); // pad == 0 for font quads

    // Rotated SDF text sets (cos_a, sin_a) in aux1.xy and rotates glyph centers around pos.
    const struct font_spec f_sdf = make_font_sdf(font_face_mono, 32);
    render_text(l + 2, f_sdf, make_pos(200, 200), str_lit("AB"),
            (struct render_text_opts) { .fg = fg, .angle = f32_pi * 0.5f });
    require(expect_eq(pass->buf[l + 2].quads.len, 2U));
    const struct gpu_quad *qr = &pass->buf[l + 2].quads.v[0];
    expect_near(qr->aux1[0], 0.0, 1e-4);
    expect_near(qr->aux1[1], 1.0, 1e-4);
    expect_gt(pass->buf[l + 2].quads.v[1].rect[1], pass->buf[l + 2].quads.v[0].rect[1]);

    render_layer_pop();
    render_clear();
    render_check_layer_empty(test_loc_here(), l);
    render_check_layer_empty(test_loc_here(), l + 1);
    render_check_layer_empty(test_loc_here(), l + 2);
    engine_test_end();
}

static void t_render_text_halo(void)
{
    engine_test_begin();

    const struct rgba fg = make_rgba(255, 255, 255, 255);
    const struct rgba halo = make_rgba(255, 0, 0, 255);
    const struct render_proj area = render_proj_rect(engine_area());

    render_layer l = render_layer_push(1);
    const struct font_spec f_sdf = make_font_sdf(font_face_mono, 32);

    // SDF halo mode emits aux1.zw = {1.0, halo_dist > 0} and halo RGBA.
    render_text(l, f_sdf, make_pos(200, 200), str_lit("A"), (struct render_text_opts) {
        .fg = fg, .halo = halo, .halo_width = 4.0f, .area = area,
    });
    const struct render_layer_buf *buf = &render_active_pass()->buf[l];
    require(expect_eq(buf->quads.len, 1U));

    expect_near(buf->quads.v[0].aux1[2], 1.0, 1e-4);
    expect_gt(buf->quads.v[0].aux1[3], 0.0);
    expect_le(buf->quads.v[0].aux1[3], 0.4501);
    expect_eq(buf->quads.v[0].meta[1], rgba_pack(halo));

    // SDF with halo_px <= 0 or rgba_nil() halo emits aux1.zw = {1.0, 0.0}.
    render_text(l, f_sdf, make_pos(200, 200), str_lit("A"), (struct render_text_opts) {
        .fg = fg, .halo = halo, .halo_width = 0.0f, .area = area,
    });
    render_text(l, f_sdf, make_pos(200, 200), str_lit("A"), (struct render_text_opts) {
        .fg = fg, .halo = halo, .halo_width = -2.0f, .area = area,
    });
    render_text(l, f_sdf, make_pos(200, 200), str_lit("A"), (struct render_text_opts) {
        .fg = fg, .halo = rgba_nil(), .halo_width = 4.0f, .area = area,
    });
    require(expect_eq(buf->quads.len, 4U));
    for (size_t q = 1; q <= 3; ++q) {
        expect_near(buf->quads.v[q].aux1[2], 1.0, 1e-4);
        expect_near(buf->quads.v[q].aux1[3], 0.0, 1e-4);
    }

    render_layer_pop();
    render_clear();
    render_check_layer_empty(test_loc_here(), l);
    engine_test_end();
}

static void t_render_large_coord_and_proj_stack(void)
{
    engine_test_begin();

    const unit mid = (unit) 1 << 31;
    const struct render_proj area = make_render_proj((double) mid, (double) mid, 1000.0, 1000.0);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_layer l = render_layer_push(2);

    // Push custom projection onto stack; opts.area = {0} inherits it.
    render_proj_push(area);
    render_rect(l, make_rect(mid + 250, mid + 500, 250, 250),
            (struct render_rect_opts) { .fill = white });
    render_line(l + 1,
            (struct line) { make_pos(mid + 100, mid + 200), make_pos(mid + 900, mid + 800) },
            (struct render_line_opts) { .a_fg = white });
    render_proj_pop();

    // Invalid projection (w <= 0) is guarded safely without div-by-zero.
    render_proj_push(make_render_proj(0, 0, 0, 100));
    render_rect(l, make_rect(0, 0, 10, 10), (struct render_rect_opts) { .fill = white });
    render_proj_pop();

    const struct render_pass *pass = render_active_pass();
    require(expect_eq(pass->buf[l].quads.len, 1U));
    // viewport is 1280x800, area is 1000x1000 -> sx=1.28, sy=0.8.
    expect_near(pass->buf[l].quads.v[0].rect[0], 375.0 * 1.28, 1e-2);
    expect_near(pass->buf[l].quads.v[0].rect[1], 625.0 * 0.8, 1e-2);
    expect_near(pass->buf[l].quads.v[0].rect[2], 125.0 * 1.28, 1e-2);
    expect_near(pass->buf[l].quads.v[0].rect[3], 125.0 * 0.8, 1e-2);

    require(expect_eq(pass->buf[l + 1].quads.len, 1U));
    expect_near(pass->buf[l + 1].quads.v[0].rect[0], 500.0 * 1.28, 1e-2);
    expect_near(pass->buf[l + 1].quads.v[0].rect[1], 500.0 * 0.8, 1e-2);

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
    render_proj_push(make_render_proj(0, 0, 100, 100));
    render_draw();

    char buf[512] = {0};
    size_t n = test_stderr_read(buf, sizeof(buf));
    expect_gt(n, 0);
    expect_not_null(strstr(buf, "unbalanced layer stack: 1"));
    expect_not_null(strstr(buf, "unbalanced clip stack: 1"));
    expect_not_null(strstr(buf, "unbalanced proj stack: 1"));

    render_proj_pop();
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
    struct render_layer_buf *buf = &render_active_pass()->buf[l];

    // 36 distinct clip-state draws emit 36 cmds (> 8) and 36 quads.
    for (unit i = 0; i < 36; ++i) {
        render_clip_push(make_rect(i, 0, 100, 100));
        render_rect(l, make_rect(i, 0, 20, 20), (struct render_rect_opts) { .fill = white });
        render_clip_pop();
    }

    expect_eq(buf->quads.len, 36U);
    expect_ge(buf->quads.cap, 36U);
    require(expect_eq(buf->cmds.len, 36U));
    expect_eq(buf->cmds.cap, 64U);

    for (size_t i = 0; i < 36; ++i) {
        expect_eq(buf->cmds.v[i].offset, (uint32_t) i);
        expect_eq(buf->cmds.v[i].count, 1U);
        expect(buf->cmds.v[i].has_clip);
        expect(rect_eq(buf->cmds.v[i].clip, make_rect((unit) i, 0, 100, 100)));
    }

    render_layer_pop();
    render_draw();
    render_clear();
    expect_eq(buf->quads.len, 0U);
    expect_eq(buf->cmds.len, 0U);
    engine_test_end();
}

static void t_render_tex_quads_and_batching(void)
{
    engine_test_begin();

    const struct rgba tint = make_rgba(255, 128, 64, 255);
    const struct render_proj area = make_render_proj(0, 0, 100, 100);
    render_layer l = render_layer_push(2);
    struct render_layer_buf *buf = &render_active_pass()->buf[l];

    // Zero or negative dst dimensions emit nothing.
    render_tex(l, 7, make_rect(0, 0, 0, 20), (struct render_tex_opts) { .tint = tint });
    render_tex(l, 7, make_rect(0, 0, 20, -4), (struct render_tex_opts) { .tint = tint });
    render_check_layer_empty(test_loc_here(), l);

    // Consecutive quads with the same texture, blend, and clip coalesce into one cmd.
    render_tex(l, 10, make_rect(0, 0, 50, 50), (struct render_tex_opts) {
        .tint = tint, .uv = uv_top_down(), .area = area,
    });
    render_tex(l, 10, make_rect(50, 0, 50, 50), (struct render_tex_opts) {
        .uv = uv_fbo(), .flip_x = true, .flip_y = true, .area = area,
    });

    // Switching texture splits the draw command.
    render_tex(l, 20, make_rect(0, 50, 50, 50), (struct render_tex_opts) { .area = area });

    // Same texture under a clip also splits the draw command.
    const struct rect clip = make_rect(10, 10, 40, 40);
    render_clip_push(clip);
    render_tex(l, 20, make_rect(50, 50, 50, 50), (struct render_tex_opts) {
        .uv = uv_fbo(), .area = area,
    });
    render_clip_pop();

    require(expect_eq(buf->quads.len, 4U));
    require(expect_eq(buf->cmds.len, 3U));

    render_check_cmd(test_loc_here(), &buf->cmds.v[0], render_cmd_quad_tex, 0, 2, false, rect_nil());
    expect_eq(buf->cmds.v[0].texture, 10U);
    render_check_cmd(test_loc_here(), &buf->cmds.v[1], render_cmd_quad_tex, 2, 1, false, rect_nil());
    expect_eq(buf->cmds.v[1].texture, 20U);
    render_check_cmd(test_loc_here(), &buf->cmds.v[2], render_cmd_quad_tex, 3, 1, true, clip);
    expect_eq(buf->cmds.v[2].texture, 20U);

    // Quad 0: tint, top-down UV, pad=0
    expect_eq(buf->quads.v[0].meta[0], rgba_pack(tint));
    expect_eq(buf->quads.v[0].meta[2], 0U);
    expect_near(buf->quads.v[0].aux0[0], 0.0, 1e-5);
    expect_near(buf->quads.v[0].aux0[1], 0.0, 1e-5);
    expect_near(buf->quads.v[0].aux0[2], 1.0, 1e-5);
    expect_near(buf->quads.v[0].aux0[3], 1.0, 1e-5);

    // Quad 1: default tint=white, uv_fbo flipped X & Y -> (1, 0, 0, 1)
    expect_eq(buf->quads.v[1].meta[0], rgba_pack(rgba_white()));
    expect_near(buf->quads.v[1].aux0[0], 1.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[1], 0.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[2], 0.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[3], 1.0, 1e-5);

    render_layer_pop();
    render_draw();
    render_clear();
    render_check_layer_empty(test_loc_here(), l);
    engine_test_end();
}

static void t_render_mesh_and_blend_targets_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 1. render_mesh draws triangles and supports edge_aa and blend modes on srgb8 target.
    struct render_target *rt_srgb = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt_srgb);

    const struct render_mesh_vert verts[] = {
        { .x = 0.0,  .y = 0.0,  .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 64.0, .y = 0.0,  .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 64.0, .y = 64.0, .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 0.0,  .y = 64.0, .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
    };
    const uint32_t elems[] = { 0, 1, 2, 0, 2, 3 };

    render_target_begin(rt_srgb, rgba_black());
    render_layer l = render_layer_push(2);
    render_mesh(l, verts, array_len(verts), elems, array_len(elems),
            (struct render_mesh_opts) {0});
    render_rect(l + 1, make_rect(16, 16, 32, 32), (struct render_rect_opts) {
        .fill = make_rgba(0, 200, 0, 255),
        .blend = render_blend_add,
    });
    render_rect(l + 1, make_rect(48, 0, 16, 16), (struct render_rect_opts) {
        .fill = rgba_white(),
        .blend = render_blend_erase,
    });
    render_text(l + 1, make_font(font_face_ui, 14), make_pos(4, 4), str_lit("Hi"),
            (struct render_text_opts) { .fg = rgba_white() });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img_srgb = render_target_read(rt_srgb);
    require(!image_is_nil(img_srgb));
    render_check_px(test_loc_here(), &img_srgb, 8, 8, make_rgba(200, 0, 0, 255), 1);
    render_check_px(test_loc_here(), &img_srgb, 32, 32, make_rgba(200, 200, 0, 255), 1);
    render_check_px(test_loc_here(), &img_srgb, 56, 8, rgba_nil(), 0);
    render_target_free(rt_srgb);

    // 2. Test rgba8, rgba16f, and r8 render_target formats.
    static const enum render_target_fmt fmts[] = {
        render_target_fmt_rgba8,
        render_target_fmt_rgba16f,
        render_target_fmt_r8,
    };
    for (size_t i = 0; i < array_len(fmts); ++i) {
        struct render_target *rt = render_target_alloc((struct render_target_opts) {
            .viewport = make_dim(16, 16),
            .fmt = fmts[i],
            .stencil = true,
        });
        require_not_null(rt);

        render_target_begin(rt, make_rgba(128, 64, 32, 255));
        render_layer lf = render_layer_push(1);
        render_rect(lf, make_rect(4, 4, 8, 8), (struct render_rect_opts) {
            .fill = make_rgba(255, 255, 255, 255),
        });
        render_layer_pop();
        render_target_end();

        locus_cleanup(image_free) struct image img = render_target_read(rt);
        require(!image_is_nil(img));
        render_check_px(test_loc_here(), &img, 8, 8, make_rgba(255, 255, 255, 255), 0);
        if (fmts[i] == render_target_fmt_r8) {
            render_check_px(test_loc_here(), &img, 1, 1, make_rgba(128, 128, 128, 255), 0);
        }
        else {
            render_check_px(test_loc_here(), &img, 1, 1, make_rgba(128, 64, 32, 255), 1);
        }
        render_target_free(rt);
    }

    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_intra_layer_order_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(10, 10, 100, 100), (struct render_rect_opts) { .fill = red });
    render_text(l, make_font(font_face_mono, 32), make_pos(16, 20), str_lit("MMMM"),
            (struct render_text_opts) { .fg = white });
    render_line(l, (struct line) { make_pos(10, 80), make_pos(110, 80) },
            (struct render_line_opts) { .a_fg = green, .width = 10.0f });
    render_rect(l, make_rect(54, 15, 50, 80), (struct render_rect_opts) { .fill = blue });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    // Uncovered region of first rect remains red.
    render_check_px(test_loc_here(), &img, 12, 12, red, 0);
    // Middle line overwrites first rect outside second rect.
    render_check_px(test_loc_here(), &img, 25, 80, green, 0);

    // Middle text overwrites first rect on the left side (outside second rect).
    bool has_white_glyph = false;
    for (uint32_t y = 20; y < 56 && !has_white_glyph; ++y) {
        for (uint32_t x = 16; x < 50 && !has_white_glyph; ++x) {
            struct rgba px = *image_at(&img, x, y);
            if (px.r > 200 && px.g > 200 && px.b > 200) has_white_glyph = true;
        }
    }
    expect(has_white_glyph);

    // Second rect overwrites both middle text and middle line on the same layer.
    for (uint32_t y = 20; y < 90; y += 5) {
        for (uint32_t x = 58; x < 100; x += 5)
            render_check_px(test_loc_here(), &img, x, y, blue, 0);
    }

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_proj_precision_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const unit off = (unit) 10000000;
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba yellow = make_rgba(255, 255, 0, 255);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);

    render_proj_push(make_render_proj((double) off, (double) off, 64.0, 64.0));
    render_rect(l, make_rect(off + 8, off + 8, 16, 16),
            (struct render_rect_opts) { .fill = red });
    render_circle(l, make_pos(off + 44, off + 16), 8.0,
            (struct render_circle_opts) { .center = green });
    render_line(l, (struct line) { make_pos(off + 8, off + 48), make_pos(off + 28, off + 48) },
            (struct render_line_opts) { .a_fg = blue, .width = 4.0f });
    render_proj_pop();

    // Sub-pixel projection offset (+0.5) paired with +0.5 mesh coords lands cleanly on [36, 52).
    render_proj_push(make_render_proj((double) off + 0.5, (double) off + 0.5, 64.0, 64.0));
    const struct render_mesh_vert mverts[] = {
        { .x = (double) off + 36.5, .y = (double) off + 36.5, .color = yellow },
        { .x = (double) off + 52.5, .y = (double) off + 36.5, .color = yellow },
        { .x = (double) off + 52.5, .y = (double) off + 52.5, .color = yellow },
        { .x = (double) off + 36.5, .y = (double) off + 52.5, .color = yellow },
    };
    const uint32_t melems[] = { 0, 1, 2, 0, 2, 3 };
    render_mesh(l, mverts, array_len(mverts), melems, array_len(melems),
            (struct render_mesh_opts) {0});
    render_proj_pop();

    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    render_check_px(test_loc_here(), &img, 7, 16, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 8, 16, red, 0);
    render_check_px(test_loc_here(), &img, 23, 16, red, 0);
    render_check_px(test_loc_here(), &img, 24, 16, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 44, 16, green, 0);
    render_check_px(test_loc_here(), &img, 18, 48, blue, 0);
    render_check_px(test_loc_here(), &img, 35, 44, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 36, 44, yellow, 0);
    render_check_px(test_loc_here(), &img, 51, 44, yellow, 0);
    render_check_px(test_loc_here(), &img, 52, 44, rgba_black(), 0);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void render_check_aa_region(
        struct test_loc loc,
        const struct image *img,
        struct rect box,
        uint8_t chan_idx)
{
    test_scope_push(loc, "box=(%ld,%ld,%ld,%ld) chan=%u", box.x, box.y, box.w, box.h, chan_idx);
    bool has_solid = false;
    bool has_aa = false;
    for (unit y = box.y; y < box.y + box.h; ++y) {
        for (unit x = box.x; x < box.x + box.w; ++x) {
            struct rgba px = *image_at((struct image *) img, (uint32_t) x, (uint32_t) y);
            const uint8_t ch[4] = { px.r, px.g, px.b, px.a };
            uint8_t v = ch[chan_idx];
            if (v >= 250) has_solid = true;
            else if (v >= 10 && v <= 245) has_aa = true;
        }
    }
    expect(has_solid);
    expect(has_aa);
    test_scope_pop();
}

static void t_render_analytic_aa_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
        .samples = 0,
    });
    require_not_null(rt);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_line(l, (struct line) { make_pos(8, 8), make_pos(56, 40) },
            (struct render_line_opts) { .a_fg = make_rgba(255, 0, 0, 255), .width = 3.0f });
    render_rect(l, make_rect(68, 8, 48, 40),
            (struct render_rect_opts) { .fill = make_rgba(0, 255, 0, 255), .radius = 12.0f });
    render_circle(l, make_pos(64, 92), 24.0,
            (struct render_circle_opts) { .center = make_rgba(0, 0, 255, 255) });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    render_check_aa_region(test_loc_here(), &img, make_rect(4, 4, 56, 42), 0);
    render_check_aa_region(test_loc_here(), &img, make_rect(64, 4, 56, 48), 1);
    render_check_aa_region(test_loc_here(), &img, make_rect(36, 64, 56, 56), 2);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_circle_cone_falloff_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_circle(l, make_pos(24, 64), 80.0, (struct render_circle_opts) {
        .center = rgba_white(),
        .angle = 0.0f,
        .spread = f32_pi * 0.25f,
        .falloff = 2.0f,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    // Inside cone axis: intensity decays monotonically with distance.
    struct rgba p_near = *image_at(&img, 28, 64);
    struct rgba p_mid = *image_at(&img, 64, 64);
    struct rgba p_far = *image_at(&img, 84, 64);
    expect_gt(p_near.r, p_mid.r);
    expect_gt(p_mid.r, p_far.r);
    expect_gt(p_far.r, 0);

    // Off-axis point inside the 45-degree half-angle cone is also lit.
    struct rgba p_diag = *image_at(&img, 64, 80);
    expect_gt(p_diag.r, 0);

    // Outside radius and outside cone angle remain background black.
    render_check_px(test_loc_here(), &img, 110, 64, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 44, 30, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 24, 30, rgba_black(), 0);
    render_check_px(test_loc_here(), &img, 10, 64, rgba_black(), 0);

    // Dual-zone light halo: white core (r <= 24) transitions to pure red at r=24,
    // then red outer halo fades smoothly to black across [24, 56].
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_circle(l, make_pos(64, 64), 56.0, (struct render_circle_opts) {
        .center = rgba_white(),
        .edge = make_rgba(255, 0, 0, 255),
        .falloff = 1.0f,
        .core_radius = 24.0f,
        .halo_falloff = 2.0f,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image halo_img = render_target_read(rt);
    require(!image_is_nil(halo_img));

    // Center is bright white; core_radius boundary (r=24 -> x=88) is pure red;
    // outer halo (r=40 -> x=104) is dimmer red with zero green/blue; outside is black.
    render_check_px(test_loc_here(), &halo_img, 64, 64, rgba_white(), 3);
    struct rgba p_core_mid = *image_at(&halo_img, 76, 64);
    struct rgba p_core_edge = *image_at(&halo_img, 88, 64);
    struct rgba p_halo_mid = *image_at(&halo_img, 104, 64);
    expect_gt(p_core_mid.g, 100);
    expect_lt(p_core_mid.g, 245);
    render_check_px(test_loc_here(), &halo_img, 88, 64, make_rgba(255, 0, 0, 255), 8);
    expect_gt(p_core_edge.r, p_halo_mid.r);
    expect_gt(p_halo_mid.r, 40);
    expect_lt(p_halo_mid.r, 180);
    expect_eq(p_halo_mid.g, 0);
    expect_eq(p_halo_mid.b, 0);
    render_check_px(test_loc_here(), &halo_img, 124, 64, rgba_black(), 0);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_mesh_textured_and_edge_aa_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 1. Textured mesh with render_wrap_repeat and u > 1.0 tiles cleanly across the quad.
    locus_cleanup(image_free) struct image tile = image_new(2, 2);
    require(!image_is_nil(tile));
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    *image_at(&tile, 0, 0) = red;
    *image_at(&tile, 1, 0) = blue;
    *image_at(&tile, 0, 1) = red;
    *image_at(&tile, 1, 1) = blue;

    uint32_t tex = render_tex_alloc(&tile, (struct render_tex_alloc_opts) {
        .wrap = render_wrap_repeat,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct render_mesh_vert tverts[] = {
        { .x = 0.0,  .y = 0.0,  .u = 0.0f, .v = 0.0f, .color = rgba_white() },
        { .x = 64.0, .y = 0.0,  .u = 4.0f, .v = 0.0f, .color = rgba_white() },
        { .x = 64.0, .y = 64.0, .u = 4.0f, .v = 1.0f, .color = rgba_white() },
        { .x = 0.0,  .y = 64.0, .u = 0.0f, .v = 1.0f, .color = rgba_white() },
    };
    const uint32_t telems[] = { 0, 1, 2, 0, 2, 3 };

    render_target_begin(rt, rgba_black());
    render_layer lt = render_layer_push(1);
    render_mesh(lt, tverts, array_len(tverts), telems, array_len(telems),
            (struct render_mesh_opts) { .tex = tex });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image timg = render_target_read(rt);
    require(!image_is_nil(timg));
    render_check_px(test_loc_here(), &timg, 4, 32, red, 0);
    render_check_px(test_loc_here(), &timg, 12, 32, blue, 0);
    render_check_px(test_loc_here(), &timg, 20, 32, red, 0);
    render_check_px(test_loc_here(), &timg, 28, 32, blue, 0);
    render_check_px(test_loc_here(), &timg, 52, 32, red, 0);
    render_check_px(test_loc_here(), &timg, 60, 32, blue, 0);

    // 2. Ribbon mesh with edge_aa = true fades smoothly at edge = -1/+1 vs solid interior (edge = 0).
    const struct rgba white = rgba_white();
    const struct render_mesh_vert rverts[] = {
        { .x = 16.0, .y = 8.0,  .edge = -1.0f, .color = white },
        { .x = 18.0, .y = 8.0,  .edge =  0.0f, .color = white },
        { .x = 46.0, .y = 8.0,  .edge =  0.0f, .color = white },
        { .x = 48.0, .y = 8.0,  .edge =  1.0f, .color = white },
        { .x = 16.0, .y = 56.0, .edge = -1.0f, .color = white },
        { .x = 18.0, .y = 56.0, .edge =  0.0f, .color = white },
        { .x = 46.0, .y = 56.0, .edge =  0.0f, .color = white },
        { .x = 48.0, .y = 56.0, .edge =  1.0f, .color = white },
    };
    const uint32_t relems[] = {
        0, 1, 5,  0, 5, 4,
        1, 2, 6,  1, 6, 5,
        2, 3, 7,  2, 7, 6,
    };

    render_target_begin(rt, rgba_black());
    render_layer lr = render_layer_push(1);
    render_mesh(lr, rverts, array_len(rverts), relems, array_len(relems),
            (struct render_mesh_opts) { .edge_aa = true });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image rimg = render_target_read(rt);
    require(!image_is_nil(rimg));
    render_check_px(test_loc_here(), &rimg, 14, 32, rgba_black(), 0);
    render_check_px(test_loc_here(), &rimg, 32, 32, white, 0);
    render_check_px(test_loc_here(), &rimg, 50, 32, rgba_black(), 0);

    struct rgba left_edge = *image_at(&rimg, 16, 32);
    struct rgba right_edge = *image_at(&rimg, 47, 32);
    expect_gt(left_edge.r, 10);
    expect_lt(left_edge.r, 245);
    expect_gt(right_edge.r, 10);
    expect_lt(right_edge.r, 245);

    render_target_free(rt);
    render_tex_free(tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_blend_modes_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 32),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 32),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba bg = make_rgba(128, 64, 200, 255);
    const struct rgba c_over = make_rgba(255, 0, 0, 128);
    const struct rgba c_add = make_rgba(128, 128, 0, 255);
    const struct rgba c_mul = make_rgba(180, 180, 0, 255);
    const struct rgba c_copy = make_rgba(0, 200, 100, 128);

    render_target_begin(rt, bg);
    render_layer l = render_layer_push(1);
    render_rect(l, make_rect(4, 4, 20, 24),
            (struct render_rect_opts) { .fill = c_over, .blend = render_blend_over });
    render_rect(l, make_rect(28, 4, 20, 24),
            (struct render_rect_opts) { .fill = c_add, .blend = render_blend_add });
    render_rect(l, make_rect(52, 4, 20, 24),
            (struct render_rect_opts) { .fill = c_mul, .blend = render_blend_mul });
    render_rect(l, make_rect(76, 4, 20, 24),
            (struct render_rect_opts) { .fill = rgba_white(), .blend = render_blend_erase });
    render_rect(l, make_rect(100, 4, 20, 24),
            (struct render_rect_opts) { .fill = c_copy, .blend = render_blend_copy });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    float bg_l[4] = {0};
    rgba_to_linear_premul(bg, bg_l);

    // 1. Over: src + dst * (1 - src.a)
    float over_l[4] = {0};
    rgba_to_linear_premul(c_over, over_l);
    const struct rgba exp_over = make_rgba(
            linear_to_srgb_u8(over_l[0] + bg_l[0] * (1.0f - over_l[3])),
            linear_to_srgb_u8(over_l[1] + bg_l[1] * (1.0f - over_l[3])),
            linear_to_srgb_u8(over_l[2] + bg_l[2] * (1.0f - over_l[3])),
            255);
    render_check_px(test_loc_here(), &img, 14, 16, exp_over, 2);

    // 2. Add: src + dst
    float add_l[4] = {0};
    rgba_to_linear_premul(c_add, add_l);
    const struct rgba exp_add = make_rgba(
            linear_to_srgb_u8(add_l[0] + bg_l[0]),
            linear_to_srgb_u8(add_l[1] + bg_l[1]),
            linear_to_srgb_u8(add_l[2] + bg_l[2]),
            255);
    render_check_px(test_loc_here(), &img, 38, 16, exp_add, 2);

    // 3. Mul: dst * src + dst * (1 - src.a)
    float mul_l[4] = {0};
    rgba_to_linear_premul(c_mul, mul_l);
    const struct rgba exp_mul = make_rgba(
            linear_to_srgb_u8(bg_l[0] * mul_l[0]),
            linear_to_srgb_u8(bg_l[1] * mul_l[1]),
            linear_to_srgb_u8(bg_l[2] * mul_l[2]),
            255);
    render_check_px(test_loc_here(), &img, 62, 16, exp_mul, 2);

    // 4. Erase: dst * (1 - src.a) -> transparent nil
    render_check_px(test_loc_here(), &img, 86, 16, rgba_nil(), 0);

    // 5. Copy: overwrites dst RGBA including semi-transparent alpha
    render_check_px(test_loc_here(), &img, 110, 16, c_copy, 2);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_nested_hdr_targets_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    struct render_target *outer = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
        .stencil = true,
    });
    struct render_target *lightmap = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_rgba16f,
        .stencil = true,
    });
    require_not_null(outer);
    require_not_null(lightmap);

    const struct rgba bg = make_rgba(128, 128, 128, 255);
    const struct rgba corner = make_rgba(200, 100, 50, 255);
    const struct rgba light = make_rgba(231, 231, 231, 255); // sRGB 231 ~= 0.799 linear (~0.8)

    // Begin outer target and queue background draws before nesting inner HDR pass.
    render_target_begin(outer, rgba_black());
    render_layer lo = render_layer_push(2);
    render_rect(lo, make_rect(0, 0, 64, 64), (struct render_rect_opts) { .fill = bg });
    render_rect(lo, make_rect(0, 0, 16, 16), (struct render_rect_opts) { .fill = corner });

    // Nested rgba16f lightmap: white corner (1.0), two overlapping 0.8 additive lights (1.6 HDR).
    render_target_begin(lightmap, rgba_black());
    render_layer ll = render_layer_push(1);
    render_rect(ll, make_rect(0, 0, 16, 16),
            (struct render_rect_opts) { .fill = rgba_white(), .blend = render_blend_copy });
    render_rect(ll, make_rect(16, 16, 32, 32),
            (struct render_rect_opts) { .fill = light, .blend = render_blend_add });
    render_rect(ll, make_rect(32, 16, 32, 32),
            (struct render_rect_opts) { .fill = light, .blend = render_blend_add });
    render_layer_pop();
    render_target_end();

    // Composite inner HDR lightmap onto outer target with multiply (0.5 linear exposure),
    // proving HDR 1.6 > 1.0 was preserved in rgba16f and prior outer draws weren't wiped.
    const struct rgba half_tint = make_rgba(188, 188, 188, 255); // sRGB 188 ~= 0.503 linear
    render_target_draw(lo + 1, lightmap, make_rect(0, 0, 64, 64), (struct render_tex_opts) {
        .tint = half_tint,
        .blend = render_blend_mul,
    });
    render_layer_pop();
    render_target_end();

    // Verify lightmap alpha stayed bounded at 1.0 after additive draws (so unpremul keeps HDR).
    locus_cleanup(image_free) struct image img_lm = render_target_read(lightmap);
    require(!image_is_nil(img_lm));
    render_check_px(test_loc_here(), &img_lm, 40, 32, make_rgba(255, 255, 255, 255), 0);

    locus_cleanup(image_free) struct image img = render_target_read(outer);
    require(!image_is_nil(img));

    float tint_l = srgb_u8_to_linear(188);
    const struct rgba exp_corner = make_rgba(
            linear_to_srgb_u8(srgb_u8_to_linear(corner.r) * tint_l),
            linear_to_srgb_u8(srgb_u8_to_linear(corner.g) * tint_l),
            linear_to_srgb_u8(srgb_u8_to_linear(corner.b) * tint_l),
            255);
    render_check_px(test_loc_here(), &img, 8, 8, exp_corner, 2);

    // Single light: 0.8 * 0.5 * bg; overlapping HDR lights: 1.6 * 0.5 * bg (> clamped 1.0 * 0.5 * bg).
    float bg_l = srgb_u8_to_linear(128);
    float light_l = srgb_u8_to_linear(231);
    uint8_t exp_single = linear_to_srgb_u8(bg_l * light_l * tint_l);
    uint8_t exp_clamped = linear_to_srgb_u8(bg_l * 1.0f * tint_l);
    uint8_t exp_hdr = linear_to_srgb_u8(bg_l * (light_l + light_l) * tint_l);
    expect_gt(exp_hdr, exp_clamped);
    expect_gt(exp_clamped, exp_single);

    render_check_px(test_loc_here(), &img, 24, 32, make_rgba(exp_single, exp_single, exp_single, 255), 2);
    render_check_px(test_loc_here(), &img, 40, 32, make_rgba(exp_hdr, exp_hdr, exp_hdr, 255), 2);
    render_check_px(test_loc_here(), &img, 8, 56, rgba_black(), 0);

    render_target_free(lightmap);
    render_target_free(outer);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_prim_options_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
        .scale = { NAN, -1.0f },
    });
    require_not_null(rt);

    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    // 1. Rotated rect, NaN angle guard, stroke-only rect, and layer 31 reachability.
    render_target_begin(rt, blue);
    render_layer l = render_layer_push(render_layer_cap);
    // Horizontal 40x8 rect centered at (32, 32) rotated 90 deg -> vertical 8x40.
    render_rect(l, make_rect(12, 28, 40, 8), (struct render_rect_opts) {
        .fill = red, .angle = f32_pi * 0.5f,
    });
    // Stroke-only rect leaves interior blue.
    render_rect(l, make_rect(72, 12, 40, 40), (struct render_rect_opts) {
        .fill = rgba_nil(), .stroke = green, .stroke_width = 3.0f,
    });
    // Layer 31 overwrites layer 0; NaN angle falls back to unrotated.
    render_rect(l, make_rect(12, 76, 20, 20), (struct render_rect_opts) { .fill = red });
    render_rect(l + render_layer_cap - 1, make_rect(12, 76, 20, 20), (struct render_rect_opts) {
        .fill = green, .angle = NAN,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img1 = render_target_read(rt);
    require(!image_is_nil(img1));
    render_check_px(test_loc_here(), &img1, 32, 16, red, 0);
    render_check_px(test_loc_here(), &img1, 32, 48, red, 0);
    render_check_px(test_loc_here(), &img1, 16, 32, blue, 0);
    render_check_px(test_loc_here(), &img1, 48, 32, blue, 0);
    render_check_px(test_loc_here(), &img1, 92, 32, blue, 0);
    render_check_px(test_loc_here(), &img1, 73, 32, green, 0);
    render_check_px(test_loc_here(), &img1, 110, 32, green, 0);
    render_check_px(test_loc_here(), &img1, 22, 86, green, 0);

    // 2. Circle hollow ring, stroke-only, and gradient+stroke / falloff+stroke under copy blend.
    render_target_begin(rt, blue);
    render_layer lc = render_layer_push(1);
    render_circle(lc, make_pos(32, 32), 20.0, (struct render_circle_opts) {
        .center = red, .inner_radius = 10.0f,
    });
    render_circle(lc, make_pos(96, 32), 20.0, (struct render_circle_opts) {
        .center = rgba_nil(), .stroke = white, .stroke_width = 3.0f,
    });
    render_circle(lc, make_pos(32, 96), 20.0, (struct render_circle_opts) {
        .center = red, .edge = green, .stroke = white, .stroke_width = 3.0f,
        .blend = render_blend_copy,
    });
    render_circle(lc, make_pos(96, 96), 20.0, (struct render_circle_opts) {
        .center = red, .falloff = 1.0f, .stroke = white, .stroke_width = 3.0f,
        .blend = render_blend_copy,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img2 = render_target_read(rt);
    require(!image_is_nil(img2));
    // Hollow ring: center is background blue, ring is red, outside is blue.
    render_check_px(test_loc_here(), &img2, 32, 32, blue, 0);
    render_check_px(test_loc_here(), &img2, 47, 32, red, 0);
    render_check_px(test_loc_here(), &img2, 56, 32, blue, 0);
    // Stroke-only circle: interior blue, border white.
    render_check_px(test_loc_here(), &img2, 96, 32, blue, 0);
    render_check_px(test_loc_here(), &img2, 114, 32, white, 0);
    // Gradient + stroke with render_blend_copy: center red (not erased!), mid mixed, border white.
    struct rgba center_g = *image_at(&img2, 32, 96);
    expect_gt(center_g.r, 240);
    expect_lt(center_g.g, 60);
    expect_eq(center_g.b, 0);
    expect_eq(center_g.a, 255);
    struct rgba mid_g = *image_at(&img2, 42, 96);
    expect_gt(mid_g.r, 100);
    expect_gt(mid_g.g, 100);
    expect_lt(mid_g.b, 20);
    expect_eq(mid_g.a, 255);
    render_check_px(test_loc_here(), &img2, 50, 96, white, 0);
    // Falloff + stroke with render_blend_copy: center near-opaque red, mid attenuated alpha, border white.
    struct rgba center_f = *image_at(&img2, 96, 96);
    expect_eq(center_f.r, 255);
    expect_eq(center_f.g, 0);
    expect_eq(center_f.b, 0);
    expect_gt(center_f.a, 240);
    struct rgba mid_f = *image_at(&img2, 106, 96);
    expect_eq(mid_f.r, 255);
    expect_eq(mid_f.g, 0);
    expect_eq(mid_f.b, 0);
    expect_gt(mid_f.a, 100);
    expect_lt(mid_f.a, 160);
    render_check_px(test_loc_here(), &img2, 114, 96, white, 0);

    // 3. Textured quad pivot rotation and SDF text halo pixel test.
    locus_cleanup(image_free) struct image tex_img = image_new(2, 2);
    require(!image_is_nil(tex_img));
    for (uint32_t y = 0; y < 2; ++y)
        for (uint32_t x = 0; x < 2; ++x)
            *image_at(&tex_img, x, y) = red;
    uint32_t tex = render_tex_alloc(&tex_img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest, .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    render_target_begin(rt, rgba_black());
    render_layer lt = render_layer_push(1);
    // Unrotated center at (44, 32) = pivot (32, 32) + (12, 0); rotated +90 deg -> (32, 44).
    render_tex(lt, tex, make_rect(36, 28, 16, 8), (struct render_tex_opts) {
        .has_pivot = true,
        .pivot = make_pos(32, 32),
        .angle = f32_pi * 0.5f,
    });
    render_text(lt, make_font_sdf(font_face_mono, 48), make_pos(64, 16), str_lit("M"),
            (struct render_text_opts) {
                .fg = white, .halo = red, .halo_width = 4.0f,
            });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img3 = render_target_read(rt);
    require(!image_is_nil(img3));
    render_check_px(test_loc_here(), &img3, 32, 44, red, 0);
    render_check_px(test_loc_here(), &img3, 44, 32, rgba_black(), 0);

    bool has_fg = false;
    bool has_halo = false;
    for (uint32_t y = 16; y < 80; ++y) {
        for (uint32_t x = 60; x < 124; ++x) {
            struct rgba px = *image_at(&img3, x, y);
            if (px.r > 230 && px.g > 230 && px.b > 230) has_fg = true;
            if (px.r > 180 && px.g < 40 && px.b < 40) has_halo = true;
        }
    }
    expect(has_fg);
    expect(has_halo);

    render_tex_free(tex);
    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

struct render_fuzz_state
{
    size_t layer_depth;
    render_layer layer_stack[render_layer_cap];
    render_layer layer_top;
    render_layer layer_max;
    size_t clip_depth;
    size_t proj_depth;
};

static float render_fuzz_f32(struct test_fuzz *fz)
{
    static constexpr float edges[] = {
        0.0f, -0.0f, 0.5f, 1.0f, -1.0f, 2.0f, -2.0f,
        f32_pi, f32_pi * 0.5f, 1e-20f, 1e20f, FLT_MAX, -FLT_MAX,
        INFINITY, -INFINITY, NAN, -NAN,
    };

    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: { return edges[test_fuzz_index(fz, array_len(edges))]; }
    case 1: { return (float) test_fuzz_f64(fz, -16.0, 64.0); }
    default: { return (float) test_fuzz_f64(fz, -1e6, 1e6); }
    }
}

static double render_fuzz_f64(struct test_fuzz *fz)
{
    static constexpr double edges[] = {
        0.0, -0.0, 0.5, 1.0, -1.0, 64.0, 800.0, 1280.0,
        (double) (1LL << 31), -((double) (1LL << 31)),
        1e-320, 1e-40, 1e-6, 1e30, 1e300, DBL_MAX, -DBL_MAX,
        INFINITY, -INFINITY, NAN, -NAN,
    };

    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: { return edges[test_fuzz_index(fz, array_len(edges))]; }
    case 1: { return test_fuzz_f64(fz, -100.0, 1500.0); }
    default: { return test_fuzz_f64(fz, -1e12, 1e12); }
    }
}

static unit render_fuzz_unit(struct test_fuzz *fz)
{
    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: { return test_fuzz_irange(fz, -200, 1500); }
    case 1: { return (1LL << 31) + test_fuzz_irange(fz, -500, 500); }
    default: { return (unit) test_fuzz_edge_i64(fz); }
    }
}

static struct pos render_fuzz_pos(struct test_fuzz *fz)
{
    return make_pos(render_fuzz_unit(fz), render_fuzz_unit(fz));
}

static struct rect render_fuzz_rect(struct test_fuzz *fz)
{
    if (test_fuzz_chance(fz, 2, 3)) {
        return make_rect(
                test_fuzz_irange(fz, -100, 1400),
                test_fuzz_irange(fz, -100, 900),
                test_fuzz_irange(fz, -16, 400),
                test_fuzz_irange(fz, -16, 400));
    }
    return make_rect(
            render_fuzz_unit(fz),
            render_fuzz_unit(fz),
            render_fuzz_unit(fz),
            render_fuzz_unit(fz));
}

static struct rgba render_fuzz_rgba(struct test_fuzz *fz)
{
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { return rgba_nil(); }
    case 1: { return rgba_white(); }
    case 2: { return make_rgba(255, 0, 0, 128); }
    default:
    {
        uint32_t raw = test_fuzz_u32(fz);
        return make_rgba(
                (uint8_t) raw,
                (uint8_t) (raw >> 8),
                (uint8_t) (raw >> 16),
                (uint8_t) (raw >> 24));
    }
    }
}

static struct render_proj render_fuzz_proj(struct test_fuzz *fz, bool allow_nil)
{
    if (allow_nil && test_fuzz_bool(fz))
        return render_proj_nil();

    switch (test_fuzz_range(fz, 0, 5))
    {
    case 0: { return render_proj_nil(); }
    case 1: { return make_render_proj(0.0, 0.0, 1280.0, 800.0); }
    case 2:
    {
        double mid = (double) (1LL << 31);
        return make_render_proj(mid + 0.5, mid + 0.5, 1000.0, 1000.0);
    }
    case 3:
    {
        return make_render_proj(
                test_fuzz_f64(fz, -100.0, 100.0),
                test_fuzz_f64(fz, -100.0, 100.0),
                test_fuzz_f64(fz, -50.0, 2000.0),
                test_fuzz_f64(fz, -50.0, 2000.0));
    }
    case 4:
    {
        return make_render_proj(
                render_fuzz_f64(fz),
                render_fuzz_f64(fz),
                render_fuzz_f64(fz),
                render_fuzz_f64(fz));
    }
    default:
    {
        return make_render_proj(
                test_fuzz_f64(fz, 0.0, 10.0),
                test_fuzz_f64(fz, 0.0, 10.0),
                test_fuzz_bool(fz) ? 1e-320 : 1e-40,
                test_fuzz_bool(fz) ? 1e-320 : 100.0);
    }
    }
}

static enum render_blend render_fuzz_blend(struct test_fuzz *fz)
{
    return (enum render_blend) test_fuzz_range(fz, 0, render_blend_len - 1);
}

static int render_fuzz_pick_layer(
        struct test_fuzz *fz, const struct render_fuzz_state *s)
{
    if (!s->layer_top) return -1;
    return (int) test_fuzz_range(fz, 0, s->layer_top - 1);
}

static void render_fuzz_check_invariants(
        struct test_loc loc, const struct render_fuzz_state *s)
{
    test_scope_push(loc, "layer_depth=%zu top=%u max=%u clip=%zu proj=%zu",
            s->layer_depth, s->layer_top, s->layer_max, s->clip_depth, s->proj_depth);

    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->layers.len, s->layer_depth);
    expect_eq(pass->layers.top, s->layer_top);
    expect_eq(pass->layers.max, s->layer_max);
    expect_eq(pass->clip.len, s->clip_depth);
    expect_eq(pass->proj.len, s->proj_depth);

    if (pass->clip.len > 0) {
        struct rect top_clip = pass->clip.stack[pass->clip.len - 1];
        expect_ge(top_clip.w, 0);
        expect_ge(top_clip.h, 0);
    }

    for (render_layer l = 0; l < render_layer_cap; ++l) {
        const struct render_layer_buf *buf = &pass->buf[l];
        for (size_t i = 0; i < buf->quads.len; ++i) {
            const struct gpu_quad *q = &buf->quads.v[i];
            for (size_t k = 0; k < 4; ++k) {
                expect_f(isfinite(q->rect[k]), "layer=%u quad=%zu rect[%zu]=%g", l, i, k, q->rect[k]);
                expect_f(isfinite(q->aux0[k]), "layer=%u quad=%zu aux0[%zu]=%g", l, i, k, q->aux0[k]);
                expect_f(isfinite(q->aux1[k]), "layer=%u quad=%zu aux1[%zu]=%g", l, i, k, q->aux1[k]);
            }
        }

        for (size_t i = 0; i < buf->verts.len; ++i) {
            const struct gpu_mesh_vert *v = &buf->verts.v[i];
            expect(isfinite(v->pos[0]));
            expect(isfinite(v->pos[1]));
            expect(isfinite(v->uv[0]));
            expect(isfinite(v->uv[1]));
            expect(isfinite(v->edge));
        }

        for (size_t i = 0; i < buf->elems.len; ++i)
            expect_lt(buf->elems.v[i], buf->verts.len);

        for (size_t i = 0; i < buf->cmds.len; ++i) {
            const struct render_cmd *cmd = &buf->cmds.v[i];
            expect_gt(cmd->count, 0U);
            expect_lt(cmd->blend, render_blend_len);
            if (cmd->kind == render_cmd_mesh) {
                expect_le((uint64_t) cmd->offset + cmd->count, (uint64_t) buf->elems.len);
            }
            else {
                expect(cmd->kind == render_cmd_quad_prim
                        || cmd->kind == render_cmd_quad_tex
                        || cmd->kind == render_cmd_quad_font);
                expect_le((uint64_t) cmd->offset + cmd->count, (uint64_t) buf->quads.len);
            }
        }
    }

    test_scope_pop();
}

static void render_fuzz_balance_and_flush(
        struct test_loc loc, struct render_fuzz_state *s, bool clear)
{
    while (s->proj_depth > 0) {
        render_proj_pop();
        s->proj_depth--;
    }
    while (s->clip_depth > 0) {
        render_clip_pop();
        s->clip_depth--;
    }
    while (s->layer_depth > 0) {
        render_layer_pop();
        s->layer_depth--;
        s->layer_top = s->layer_stack[s->layer_depth];
    }

    render_fuzz_check_invariants(loc, s);

    test_stderr_clear();
    render_draw();
    char err[512] = {0};
    expect_eq(test_stderr_read(err, sizeof(err)), 0U);

    if (!clear) return;

    render_clear();
    s->layer_max = 0;
    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->layers.top, 0U);
    expect_eq(pass->layers.max, 0U);
    expect_eq(pass->layers.len, 0U);
    expect_eq(pass->clip.len, 0U);
    expect_eq(pass->proj.len, 0U);
    for (render_layer l = 0; l < render_layer_cap; ++l)
        render_check_layer_empty(loc, l);
}

static void render_fuzz_op_layer_push(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    if (s->layer_depth >= render_layer_cap || s->layer_top >= render_layer_cap)
        return;

    render_layer rem = render_layer_cap - s->layer_top;
    render_layer n = (render_layer) test_fuzz_range(
            fz, 1, test_fuzz_bool(fz) ? locus_min(rem, (render_layer) 4) : rem);
    render_layer prev = render_layer_push(n);
    expect_eq(prev, s->layer_top);

    s->layer_stack[s->layer_depth++] = prev;
    s->layer_top = (render_layer) (s->layer_top + n);
    s->layer_max = locus_max(s->layer_max, s->layer_top);
}

static void render_fuzz_op_layer_push_max(
        struct test_fuzz *, struct render_fuzz_state *s)
{
    if (s->layer_depth >= render_layer_cap || s->layer_max >= render_layer_cap)
        return;

    render_layer prev_top = s->layer_top;
    render_layer m = render_layer_push_max();
    expect_eq(m, s->layer_max);

    s->layer_stack[s->layer_depth++] = prev_top;
    s->layer_top = (render_layer) (m + 1);
    s->layer_max = s->layer_top;
}

static void render_fuzz_op_layer_pop(
        struct test_fuzz *, struct render_fuzz_state *s)
{
    if (!s->layer_depth) return;
    render_layer_pop();
    s->layer_depth--;
    s->layer_top = s->layer_stack[s->layer_depth];
}

static void render_fuzz_op_clip_push(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    if (s->clip_depth >= render_clip_cap) return;
    render_clip_push(render_fuzz_rect(fz));
    s->clip_depth++;
}

static void render_fuzz_op_clip_pop(
        struct test_fuzz *, struct render_fuzz_state *s)
{
    if (!s->clip_depth) return;
    render_clip_pop();
    s->clip_depth--;
}

static void render_fuzz_op_proj_push(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    if (s->proj_depth >= render_proj_cap) return;
    render_proj_push(render_fuzz_proj(fz, false));
    s->proj_depth++;
}

static void render_fuzz_op_proj_pop(
        struct test_fuzz *, struct render_fuzz_state *s)
{
    if (!s->proj_depth) return;
    render_proj_pop();
    s->proj_depth--;
}

static void render_fuzz_op_rect(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    render_rect((render_layer) l, render_fuzz_rect(fz), (struct render_rect_opts) {
        .fill = render_fuzz_rgba(fz),
        .stroke = render_fuzz_rgba(fz),
        .stroke_width = render_fuzz_f32(fz),
        .radius = render_fuzz_f32(fz),
        .angle = render_fuzz_f32(fz),
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_line(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    struct pos a = render_fuzz_pos(fz);
    struct pos b = test_fuzz_chance(fz, 1, 5) ? a : render_fuzz_pos(fz);
    static constexpr enum render_cap caps[] = {
        render_cap_round, render_cap_butt, render_cap_square,
    };

    render_line((render_layer) l, (struct line) { a, b }, (struct render_line_opts) {
        .a_fg = render_fuzz_rgba(fz),
        .b_fg = render_fuzz_rgba(fz),
        .width = render_fuzz_f32(fz),
        .cap = caps[test_fuzz_index(fz, array_len(caps))],
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_circle(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    render_circle((render_layer) l, render_fuzz_pos(fz), render_fuzz_f64(fz),
            (struct render_circle_opts) {
                .center = render_fuzz_rgba(fz),
                .edge = render_fuzz_rgba(fz),
                .stroke = render_fuzz_rgba(fz),
                .stroke_width = render_fuzz_f32(fz),
                .inner_radius = render_fuzz_f32(fz),
                .angle = render_fuzz_f32(fz),
                .spread = render_fuzz_f32(fz),
                .falloff = render_fuzz_f32(fz),
                .core_radius = render_fuzz_f32(fz),
                .halo_falloff = render_fuzz_f32(fz),
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_tex(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    struct uv uv = uv_nil();
    switch (test_fuzz_range(fz, 0, 3))
    {
    case 0: { uv = uv_nil(); break; }
    case 1: { uv = uv_top_down(); break; }
    case 2: { uv = uv_fbo(); break; }
    default:
    {
        uv = make_uv(
                render_fuzz_f32(fz), render_fuzz_f32(fz),
                render_fuzz_f32(fz), render_fuzz_f32(fz));
        break;
    }
    }

    uint32_t tex = (uint32_t) test_fuzz_range(fz, 1, 4);
    render_tex((render_layer) l, tex, render_fuzz_rect(fz), (struct render_tex_opts) {
        .tint = render_fuzz_rgba(fz),
        .uv = uv,
        .angle = render_fuzz_f32(fz),
        .pivot = render_fuzz_pos(fz),
        .has_pivot = test_fuzz_bool(fz),
        .flip_x = test_fuzz_bool(fz),
        .flip_y = test_fuzz_bool(fz),
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_text(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    static constexpr uint16_t px_opts[] = { 8, 12, 16, 24, 32 };
    enum font_face face = (enum font_face) test_fuzz_range(
            fz, font_face_ui, font_face_len - 1);
    uint16_t px = px_opts[test_fuzz_index(fz, array_len(px_opts))];
    struct font_spec spec = test_fuzz_bool(fz)
        ? make_font(face, px)
        : make_font_sdf(face, px);

    char buf[32] = { 0 };
    size_t len = 0;
    if (test_fuzz_chance(fz, 1, 4)) {
        len = test_fuzz_len(fz, 0, sizeof(buf) - 1);
        test_fuzz_bytes(fz, buf, len);
    }
    else {
        len = test_fuzz_utf8(fz, buf, sizeof(buf), true);
    }

    render_text((render_layer) l, spec, render_fuzz_pos(fz), make_str(buf, len),
            (struct render_text_opts) {
                .fg = render_fuzz_rgba(fz),
                .halo = render_fuzz_rgba(fz),
                .halo_width = render_fuzz_f32(fz),
                .angle = render_fuzz_f32(fz),
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_mesh(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    struct render_mesh_vert verts[8] = { 0 };
    uint32_t elems[12] = { 0 };

    size_t vert_len = (size_t) test_fuzz_range(fz, 1, array_len(verts));
    for (size_t i = 0; i < vert_len; ++i) {
        verts[i] = (struct render_mesh_vert) {
            .x = render_fuzz_f64(fz),
            .y = render_fuzz_f64(fz),
            .u = render_fuzz_f32(fz),
            .v = render_fuzz_f32(fz),
            .edge = render_fuzz_f32(fz),
            .color = render_fuzz_rgba(fz),
        };
    }

    size_t elem_len = 0;
    if (test_fuzz_chance(fz, 1, 4)) {
        // Invalid/non-multiple-of-3 element count or null pointers.
        static constexpr size_t bad_lens[] = { 0, 1, 2, 4, 5 };
        elem_len = bad_lens[test_fuzz_index(fz, array_len(bad_lens))];
    }
    else {
        elem_len = (size_t) test_fuzz_range(fz, 1, 4) * 3;
    }

    for (size_t i = 0; i < elem_len; ++i)
        elems[i] = (uint32_t) test_fuzz_index(fz, vert_len);

    const struct render_mesh_vert *vptr = test_fuzz_chance(fz, 1, 16) ? nullptr : verts;
    const uint32_t *eptr = test_fuzz_chance(fz, 1, 16) ? nullptr : elems;
    size_t vlen = test_fuzz_chance(fz, 1, 16) ? 0 : vert_len;

    render_mesh((render_layer) l, vptr, vlen, eptr, elem_len, (struct render_mesh_opts) {
        .tex = test_fuzz_bool(fz) ? (uint32_t) test_fuzz_range(fz, 1, 4) : 0,
        .edge_aa = test_fuzz_bool(fz),
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_scissor(
        struct test_fuzz *fz, struct render_fuzz_state *)
{
    struct rect clip = render_fuzz_rect(fz);
    int32_t sc[4] = { 0 };
    render_scissor_rect(clip, sc);

    struct dim vp = engine_viewport();
    expect_ge(sc[0], 0);
    expect_ge(sc[1], 0);
    expect_ge(sc[2], 0);
    expect_ge(sc[3], 0);
    expect_le((int64_t) sc[0] + sc[2], vp.w);
    expect_le((int64_t) sc[1] + sc[3], vp.h);
}

static void render_fuzz_op_flush(
        struct test_fuzz *, struct render_fuzz_state *s)
{
    render_fuzz_balance_and_flush(test_loc_here(), s, true);
}

static void t_render_fuzz(void)
{
    static const test_fuzz_op_t(struct render_fuzz_state) ops[] = {
        { 3, "layer_push",     render_fuzz_op_layer_push },
        { 1, "layer_push_max", render_fuzz_op_layer_push_max },
        { 2, "layer_pop",      render_fuzz_op_layer_pop },
        { 2, "clip_push",      render_fuzz_op_clip_push },
        { 2, "clip_pop",       render_fuzz_op_clip_pop },
        { 2, "proj_push",      render_fuzz_op_proj_push },
        { 2, "proj_pop",       render_fuzz_op_proj_pop },
        { 4, "rect",           render_fuzz_op_rect },
        { 4, "line",           render_fuzz_op_line },
        { 4, "circle",         render_fuzz_op_circle },
        { 3, "tex",            render_fuzz_op_tex },
        { 3, "text",           render_fuzz_op_text },
        { 3, "mesh",           render_fuzz_op_mesh },
        { 2, "scissor",        render_fuzz_op_scissor },
        { 1, "flush",          render_fuzz_op_flush },
    };

    static const struct
    {
        struct dim win, vp;
        struct engine_scale scale;
    } view_presets[] = {
        { { 1280, 800 }, { 1280, 800 }, { 1.0f, 1.0f } },
        { { 1280, 800 }, { 2560, 1600 }, { 2.0f, 2.0f } },
        { { 1280, 800 }, { 1920, 1200 }, { 1.5f, 1.5f } },
        { { 64, 64 }, { 64, 64 }, { 1.0f, 1.0f } },
    };

    engine_test_begin();
    fonts_ensure_ft();

    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(64);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        render_clear();

        if (fonts.atlas.shelf.y > font_atlas_h / 2) {
            htable_clear(&fonts.glyphs.map);
            arr_clear(&fonts.glyphs.list);
            fonts.atlas.shelf = (typeof(fonts.atlas.shelf)) {
                .x = font_atlas_pad,
                .y = font_atlas_pad,
            };
            fonts.atlas.full = false;
        }

        auto vp = &view_presets[test_fuzz_index(&fz, array_len(view_presets))];
        test_set_window(vp->win, vp->vp, vp->scale);

        struct render_fuzz_state s = { 0 };
        render_fuzz_op_layer_push(&fz, &s);
        test_fuzz_steps(&fz, &s, ops, 16, 48, render_fuzz_check_invariants);
        render_fuzz_balance_and_flush(test_loc_here(), &s, true);
    }

    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case render_tests[] = {
    test_case(render_layer_stack),
    test_case(render_clip_stack_and_intersection),
    test_case(render_prim_rects_and_lines),
    test_case(render_prim_circles),
    test_case(render_cmd_coalescing_and_clip),
    test_case(render_scissor_rect),
    test_case(render_text_raster_and_rotation),
    test_case(render_text_halo),
    test_case(render_large_coord_and_proj_stack),
    test_case(render_unbalanced_stack_diagnostics),
    test_case(render_buffer_growth_and_clip_realloc),
    test_case(render_tex_quads_and_batching),
    test_case(render_mesh_and_blend_targets_gl),
    test_case(render_intra_layer_order_gl),
    test_case(render_proj_precision_gl),
    test_case(render_analytic_aa_gl),
    test_case(render_circle_cone_falloff_gl),
    test_case(render_mesh_textured_and_edge_aa_gl),
    test_case(render_blend_modes_gl),
    test_case(render_nested_hdr_targets_gl),
    test_case(render_prim_options_gl),
    test_fuzz_case(render_fuzz),
};
