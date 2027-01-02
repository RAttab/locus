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

    // Reach top layer via render_layer_push_max() after max == cap - 1, and via push(render_layer_cap).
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
    // Dashed stroke also emits 1 quad with stroke in meta[3] and dash params packed.
    render_circle(base + 1, make_pos(150, 150), 20.0, (struct render_circle_opts) {
        .center = red,
        .stroke = white,
        .stroke_width = 3.0f,
        .dash = { .len = 6.0f, .gap = 4.0f, .phase = -2.0f },
    });
    const struct render_layer_buf *b1 = &render_active_pass()->buf[base + 1];
    require(expect_eq(b1->quads.len, 2U));
    expect_eq(b1->quads.v[0].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[0].meta[1], rgba_pack(blue));
    expect_eq(b1->quads.v[0].meta[2], (uint32_t) render_quad_circle);
    expect_eq(b1->quads.v[0].meta[3], rgba_pack(white));
    expect_near(b1->quads.v[0].aux0[1], 3.0, 1e-4);

    expect_eq(b1->quads.v[1].meta[0], rgba_pack(red));
    expect_eq(b1->quads.v[1].meta[1], rgba_pack(red));
    expect_eq(b1->quads.v[1].meta[2], (uint32_t) render_quad_circle);
    expect_eq(b1->quads.v[1].meta[3], rgba_pack(white));
    expect_near(b1->quads.v[1].aux0[1], 3.0, 1e-4);
    expect_near(b1->quads.v[1].aux0[3], 6.0, 1e-4);
    expect_near(b1->quads.v[1].aux1[2], 4.0, 1e-4);
    expect_near(b1->quads.v[1].aux1[3], 8.0, 1e-4);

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

    // Projective v*q / edge*q float overflow must reject the mesh cleanly.
    locus_cleanup(mesh_free) struct mesh ovf = { .proj_v = true };
    struct mesh_vert v0 = { .x = 10, .y = 10, .v = 1e20f, .edge = 1.0f, .q = 1e20f, .color = white };
    struct mesh_vert v1 = { .x = 40, .y = 10, .v = 0.0f, .edge = 1.0f, .q = 1.0f, .color = white };
    struct mesh_vert v2 = { .x = 10, .y = 40, .v = 0.0f, .edge = 1.0f, .q = 1.0f, .color = white };
    arr_push(&ovf.verts, v0);
    arr_push(&ovf.verts, v1);
    arr_push(&ovf.verts, v2);
    arr_push(&ovf.elems, 0U);
    arr_push(&ovf.elems, 1U);
    arr_push(&ovf.elems, 2U);
    render_mesh(l, &ovf, (struct render_mesh_opts) { .color = white });
    expect_eq(render_active_pass()->buf[l].verts.len, 0U);
    expect_eq(render_active_pass()->buf[l].elems.len, 0U);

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
    expect_eq(buf->quads.v[1].meta[3], 0U);
    expect_near(buf->quads.v[1].aux0[0], 1.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[1], 0.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[2], 0.0, 1e-5);
    expect_near(buf->quads.v[1].aux0[3], 1.0, 1e-5);

    // alpha_mask packs bit 0 in meta[3] while keeping render_cmd_quad_tex coalescing intact.
    render_tex(l, 20, make_rect(0, 0, 25, 25), (struct render_tex_opts) {
        .tint = tint, .alpha_mask = true, .area = area,
    });
    require(expect_eq(buf->quads.v[4].meta[3], 1U));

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

    struct mesh_vert verts[] = {
        { .x = 0.0,  .y = 0.0,  .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 64.0, .y = 0.0,  .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 64.0, .y = 64.0, .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
        { .x = 0.0,  .y = 64.0, .edge = 0.0f, .color = make_rgba(200, 0, 0, 255) },
    };
    uint32_t elems[] = { 0, 1, 2, 0, 2, 3 };
    const struct mesh m = {
        .verts = { .v = verts, .len = array_len(verts), .cap = array_len(verts) },
        .elems = { .v = elems, .len = array_len(elems), .cap = array_len(elems) },
    };

    render_target_begin(rt_srgb, rgba_black());
    render_layer l = render_layer_push(2);
    render_mesh(l, &m, (struct render_mesh_opts) {0});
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
    engine_check_px(test_loc_here(), &img_srgb, 8, 8, make_rgba(200, 0, 0, 255), 1);
    engine_check_px(test_loc_here(), &img_srgb, 32, 32, make_rgba(200, 200, 0, 255), 1);
    engine_check_px(test_loc_here(), &img_srgb, 56, 8, rgba_nil(), 0);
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
        engine_check_px(test_loc_here(), &img, 8, 8, make_rgba(255, 255, 255, 255), 0);
        if (fmts[i] == render_target_fmt_r8) {
            engine_check_px(test_loc_here(), &img, 1, 1, make_rgba(128, 128, 128, 255), 0);
        }
        else {
            engine_check_px(test_loc_here(), &img, 1, 1, make_rgba(128, 64, 32, 255), 1);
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
    engine_check_px(test_loc_here(), &img, 12, 12, red, 0);
    // Middle line overwrites first rect outside second rect.
    engine_check_px(test_loc_here(), &img, 25, 80, green, 0);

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
            engine_check_px(test_loc_here(), &img, x, y, blue, 0);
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
    struct mesh_vert mverts[] = {
        { .x = (double) off + 36.5, .y = (double) off + 36.5, .color = yellow },
        { .x = (double) off + 52.5, .y = (double) off + 36.5, .color = yellow },
        { .x = (double) off + 52.5, .y = (double) off + 52.5, .color = yellow },
        { .x = (double) off + 36.5, .y = (double) off + 52.5, .color = yellow },
    };
    uint32_t melems[] = { 0, 1, 2, 0, 2, 3 };
    const struct mesh mm = {
        .verts = { .v = mverts, .len = array_len(mverts), .cap = array_len(mverts) },
        .elems = { .v = melems, .len = array_len(melems), .cap = array_len(melems) },
    };
    render_mesh(l, &mm, (struct render_mesh_opts) {0});
    render_proj_pop();

    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    engine_check_px(test_loc_here(), &img, 7, 16, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 8, 16, red, 0);
    engine_check_px(test_loc_here(), &img, 23, 16, red, 0);
    engine_check_px(test_loc_here(), &img, 24, 16, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 44, 16, green, 0);
    engine_check_px(test_loc_here(), &img, 18, 48, blue, 0);
    engine_check_px(test_loc_here(), &img, 35, 44, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 36, 44, yellow, 0);
    engine_check_px(test_loc_here(), &img, 51, 44, yellow, 0);
    engine_check_px(test_loc_here(), &img, 52, 44, rgba_black(), 0);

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

static void t_render_circle_cone_and_dash_gl(void)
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

    // 1. Spotlight cone wedge with radial center -> edge gradient.
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_circle(l, make_pos(24, 64), 80.0, (struct render_circle_opts) {
        .center = rgba_white(),
        .edge = make_rgba(64, 64, 64, 255),
        .angle = 0.0f,
        .spread = f32_pi * 0.25f,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    struct rgba p_near = *image_at(&img, 28, 64);
    struct rgba p_mid = *image_at(&img, 64, 64);
    struct rgba p_far = *image_at(&img, 84, 64);
    expect_gt(p_near.r, p_mid.r);
    expect_gt(p_mid.r, p_far.r);
    expect_gt(p_far.r, 0);

    struct rgba p_diag = *image_at(&img, 64, 80);
    expect_gt(p_diag.r, 0);

    engine_check_px(test_loc_here(), &img, 110, 64, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 44, 30, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 24, 30, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img, 10, 64, rgba_black(), 0);

    // 2. Dashed lines: exact dash/gap period, phase shift, and NaN/zero fallback to solid.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_line(l, (struct line) { make_pos(10, 24), make_pos(110, 24) }, (struct render_line_opts) {
        .a_fg = rgba_white(), .width = 4.0f, .cap = render_cap_butt,
        .dash = { .len = 10.0f, .gap = 10.0f, .phase = 0.0f },
    });
    render_line(l, (struct line) { make_pos(10, 48), make_pos(110, 48) }, (struct render_line_opts) {
        .a_fg = rgba_white(), .width = 4.0f, .cap = render_cap_butt,
        .dash = { .len = 10.0f, .gap = 10.0f, .phase = -10.0f },
    });
    render_line(l, (struct line) { make_pos(10, 72), make_pos(110, 72) }, (struct render_line_opts) {
        .a_fg = rgba_white(), .width = 4.0f, .cap = render_cap_butt,
        .dash = { .len = NAN, .gap = 10.0f },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image dash_img = render_target_read(rt);
    require(!image_is_nil(dash_img));
    // Line 1 (phase=0): [10..20] on, [20..30] off, [30..40] on, [40..50] off.
    engine_check_px(test_loc_here(), &dash_img, 15, 24, rgba_white(), 1);
    engine_check_px(test_loc_here(), &dash_img, 25, 24, rgba_black(), 1);
    engine_check_px(test_loc_here(), &dash_img, 35, 24, rgba_white(), 1);
    engine_check_px(test_loc_here(), &dash_img, 45, 24, rgba_black(), 1);
    // Line 2 (phase=-10 -> inverted phase): [10..20] off, [20..30] on, [30..40] off.
    engine_check_px(test_loc_here(), &dash_img, 15, 48, rgba_black(), 1);
    engine_check_px(test_loc_here(), &dash_img, 25, 48, rgba_white(), 1);
    engine_check_px(test_loc_here(), &dash_img, 35, 48, rgba_black(), 1);
    // Line 3 (invalid NaN dash): falls back cleanly to a solid line.
    engine_check_px(test_loc_here(), &dash_img, 15, 72, rgba_white(), 1);
    engine_check_px(test_loc_here(), &dash_img, 25, 72, rgba_white(), 1);

    // 3. Dashed circles: stroke-only ring (seamless around full 360 deg), filled circle
    //    with dashed stroke (solid interior preserved), and hollow inner_radius ring.
    const struct rgba red = make_rgba(255, 0, 0, 255);
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_circle(l, make_pos(64, 64), 48.0, (struct render_circle_opts) {
        .stroke = rgba_white(),
        .stroke_width = 4.0f,
        .dash = { .len = 10.0f, .gap = 10.0f },
    });
    render_circle(l, make_pos(64, 64), 24.0, (struct render_circle_opts) {
        .center = red,
        .stroke = rgba_white(),
        .stroke_width = 4.0f,
        .dash = { .len = 8.0f, .gap = 8.0f },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image ring_img = render_target_read(rt);
    require(!image_is_nil(ring_img));
    // Solid fill inside inner circle preserved; gap between rings is black.
    engine_check_px(test_loc_here(), &ring_img, 64, 64, red, 1);
    engine_check_px(test_loc_here(), &ring_img, 98, 64, rgba_black(), 1);

    // Sample around the outer dashed stroke (r = 46): must contain both lit dashes
    // and dark gaps, with balanced coverage (~50% duty).
    int on_cnt = 0, off_cnt = 0;
    for (int i = 0; i < 180; ++i) {
        double a = (2.0 * M_PI * (double) i) / 180.0;
        uint32_t sx = (uint32_t) llround(64.0 + 46.0 * cos(a));
        uint32_t sy = (uint32_t) llround(64.0 + 46.0 * sin(a));
        uint8_t r = image_at(&ring_img, sx, sy)->r;
        if (r > 200) on_cnt++;
        else if (r < 30) off_cnt++;
    }
    expect_gt(on_cnt, 50);
    expect_gt(off_cnt, 50);

    // Hollow inner_radius ring with stroke_width == 0 also dashes cleanly.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_circle(l, make_pos(64, 64), 40.0, (struct render_circle_opts) {
        .center = rgba_white(),
        .inner_radius = 34.0f,
        .dash = { .len = 10.0f, .gap = 10.0f },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image hollow_img = render_target_read(rt);
    require(!image_is_nil(hollow_img));
    engine_check_px(test_loc_here(), &hollow_img, 64, 64, rgba_black(), 0);
    int hon = 0, hoff = 0;
    for (int i = 0; i < 180; ++i) {
        double a = (2.0 * M_PI * (double) i) / 180.0;
        uint32_t sx = (uint32_t) llround(64.0 + 37.0 * cos(a));
        uint32_t sy = (uint32_t) llround(64.0 + 37.0 * sin(a));
        uint8_t r = image_at(&hollow_img, sx, sy)->r;
        if (r > 200) hon++;
        else if (r < 30) hoff++;
    }
    expect_gt(hon, 50);
    expect_gt(hoff, 50);

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_checker_dashed_rect_and_grid_gl(void)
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
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);

    // 1. Single-quad checkerboard with rounded corners & inset stroke.
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_checker(l, make_rect(16, 16, 64, 64), (struct render_checker_opts) {
        .a = red, .b = blue, .cell = 16.0f,
        .radius = 12.0f, .stroke = rgba_white(), .stroke_width = 2.0f,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image chk = render_target_read(rt);
    require(!image_is_nil(chk));
    // Rounded corner exterior stays black; interior cells alternate A/B; border is white.
    engine_check_px(test_loc_here(), &chk, 17, 17, rgba_black(), 1);
    engine_check_px(test_loc_here(), &chk, 24, 24, red, 1);
    engine_check_px(test_loc_here(), &chk, 40, 24, blue, 1);
    engine_check_px(test_loc_here(), &chk, 24, 40, blue, 1);
    engine_check_px(test_loc_here(), &chk, 40, 40, red, 1);
    engine_check_px(test_loc_here(), &chk, 48, 16, rgba_white(), 2);

    // 2. Dashed rect border (sharp fill+stroke and rounded border-only).
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_rect(l, make_rect(12, 12, 104, 104), (struct render_rect_opts) {
        .fill = blue, .stroke = rgba_white(), .stroke_width = 4.0f,
        .dash = { .len = 10.0f, .gap = 10.0f },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image drect = render_target_read(rt);
    require(!image_is_nil(drect));
    // Interior fill stays solid blue.
    engine_check_px(test_loc_here(), &drect, 64, 64, blue, 1);
    // Top and right borders must contain both white dashes and blue gaps.
    int top_on = 0, top_off = 0, right_on = 0, right_off = 0;
    for (uint32_t i = 16; i < 112; ++i) {
        struct rgba pt = *image_at(&drect, i, 13);
        if (pt.r > 200 && pt.g > 200) top_on++;
        else if (pt.r < 30 && pt.b > 200) top_off++;

        struct rgba pr = *image_at(&drect, 114, i);
        if (pr.r > 200 && pr.g > 200) right_on++;
        else if (pr.r < 30 && pr.b > 200) right_off++;
    }
    expect_gt(top_on, 25);
    expect_gt(top_off, 25);
    expect_gt(right_on, 25);
    expect_gt(right_off, 25);

    // Rounded border-only dashed rect clips corners and alternates dashes/gaps cleanly.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_rect(l, make_rect(16, 16, 96, 96), (struct render_rect_opts) {
        .stroke = green, .stroke_width = 4.0f, .radius = 16.0f,
        .dash = { .len = 10.0f, .gap = 10.0f },
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image rrect = render_target_read(rt);
    require(!image_is_nil(rrect));
    engine_check_px(test_loc_here(), &rrect, 18, 18, rgba_black(), 1);
    engine_check_px(test_loc_here(), &rrect, 64, 64, rgba_black(), 1);
    int r_on = 0, r_off = 0;
    for (uint32_t x = 34; x < 94; ++x) {
        uint8_t g = image_at(&rrect, x, 17)->g;
        if (g > 200) r_on++;
        else if (g < 30) r_off++;
    }
    expect_gt(r_on, 15);
    expect_gt(r_off, 15);

    // 3. Single-quad square grid across all 4 styles (origin=(12,16), step=24).
    const struct rect gdst = make_rect(8, 8, 112, 112);
    const struct pt gorig = make_pt(12.0, 16.0);
    // Vertices at x = 12, 36, 60, 84, 108; y = 16, 40, 64, 88, 112.

    // 3a. Solid grid: vertical & horizontal lines lit, interior dark, outside dst dark.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_grid(l, gdst, (struct render_grid_opts) {
        .color = rgba_white(), .origin = gorig, .step = 24.0, .width = 2.0f,
        .style = render_grid_solid,
    });
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image g_solid = render_target_read(rt);
    require(!image_is_nil(g_solid));
    engine_check_px(test_loc_here(), &g_solid, 60, 64, rgba_white(), 1); // vertex
    engine_check_px(test_loc_here(), &g_solid, 60, 52, rgba_white(), 1); // vertical line
    engine_check_px(test_loc_here(), &g_solid, 48, 64, rgba_white(), 1); // horizontal line
    engine_check_px(test_loc_here(), &g_solid, 48, 52, rgba_black(), 1); // cell center
    engine_check_px(test_loc_here(), &g_solid, 60, 4, rgba_black(), 1);  // outside dst

    // 3b. Dashed grid: edge midpoints lit, vertex intersections dark (gap!).
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_grid(l, gdst, (struct render_grid_opts) {
        .color = rgba_white(), .origin = gorig, .step = 24.0, .width = 2.0f,
        .mark = 0.6f, .style = render_grid_dashed,
    });
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image g_dash = render_target_read(rt);
    require(!image_is_nil(g_dash));
    engine_check_px(test_loc_here(), &g_dash, 60, 64, rgba_black(), 1); // gap at vertex
    engine_check_px(test_loc_here(), &g_dash, 60, 52, rgba_white(), 1); // vertical dash mid
    engine_check_px(test_loc_here(), &g_dash, 48, 64, rgba_white(), 1); // horizontal dash mid
    engine_check_px(test_loc_here(), &g_dash, 48, 52, rgba_black(), 1); // cell center

    // 3c. Dots grid: vertex lit, 6 px away along line dark.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_grid(l, gdst, (struct render_grid_opts) {
        .color = rgba_white(), .origin = gorig, .step = 24.0, .width = 4.0f,
        .style = render_grid_dots,
    });
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image g_dots = render_target_read(rt);
    require(!image_is_nil(g_dots));
    engine_check_px(test_loc_here(), &g_dots, 60, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &g_dots, 66, 64, rgba_black(), 1);
    engine_check_px(test_loc_here(), &g_dots, 60, 70, rgba_black(), 1);

    // 3d. Crosshair grid: vertex and +-4 px arms lit, +-9 px dark, diagonal (63,67) dark.
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_grid(l, gdst, (struct render_grid_opts) {
        .color = rgba_white(), .origin = gorig, .step = 24.0, .width = 2.0f,
        .mark = 5.0f, .style = render_grid_crosshair,
    });
    render_layer_pop();
    render_target_end();
    locus_cleanup(image_free) struct image g_cross = render_target_read(rt);
    require(!image_is_nil(g_cross));
    engine_check_px(test_loc_here(), &g_cross, 60, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &g_cross, 64, 64, rgba_white(), 1);
    engine_check_px(test_loc_here(), &g_cross, 60, 68, rgba_white(), 1);
    engine_check_px(test_loc_here(), &g_cross, 69, 64, rgba_black(), 1);
    engine_check_px(test_loc_here(), &g_cross, 63, 67, rgba_black(), 1);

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
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_repeat,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    struct mesh_vert tverts[] = {
        { .x = 0.0,  .y = 0.0,  .u = 0.0f, .v = 0.0f, .color = rgba_white() },
        { .x = 64.0, .y = 0.0,  .u = 4.0f, .v = 0.0f, .color = rgba_white() },
        { .x = 64.0, .y = 64.0, .u = 4.0f, .v = 1.0f, .color = rgba_white() },
        { .x = 0.0,  .y = 64.0, .u = 0.0f, .v = 1.0f, .color = rgba_white() },
    };
    uint32_t telems[] = { 0, 1, 2, 0, 2, 3 };
    const struct mesh tmesh = {
        .verts = { .v = tverts, .len = array_len(tverts), .cap = array_len(tverts) },
        .elems = { .v = telems, .len = array_len(telems), .cap = array_len(telems) },
    };

    render_target_begin(rt, rgba_black());
    render_layer lt = render_layer_push(1);
    render_mesh(lt, &tmesh, (struct render_mesh_opts) { .tex = tex });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image timg = render_target_read(rt);
    require(!image_is_nil(timg));
    engine_check_px(test_loc_here(), &timg, 4, 32, red, 0);
    engine_check_px(test_loc_here(), &timg, 12, 32, blue, 0);
    engine_check_px(test_loc_here(), &timg, 20, 32, red, 0);
    engine_check_px(test_loc_here(), &timg, 28, 32, blue, 0);
    engine_check_px(test_loc_here(), &timg, 52, 32, red, 0);
    engine_check_px(test_loc_here(), &timg, 60, 32, blue, 0);

    // 2. Ribbon mesh with edge_aa = true fades smoothly at edge = -1/+1 vs solid interior (edge = 0).
    const struct rgba white = rgba_white();
    struct mesh_vert rverts[] = {
        { .x = 16.0, .y = 8.0,  .edge = -1.0f, .color = white },
        { .x = 18.0, .y = 8.0,  .edge =  0.0f, .color = white },
        { .x = 46.0, .y = 8.0,  .edge =  0.0f, .color = white },
        { .x = 48.0, .y = 8.0,  .edge =  1.0f, .color = white },
        { .x = 16.0, .y = 56.0, .edge = -1.0f, .color = white },
        { .x = 18.0, .y = 56.0, .edge =  0.0f, .color = white },
        { .x = 46.0, .y = 56.0, .edge =  0.0f, .color = white },
        { .x = 48.0, .y = 56.0, .edge =  1.0f, .color = white },
    };
    uint32_t relems[] = {
        0, 1, 5,  0, 5, 4,
        1, 2, 6,  1, 6, 5,
        2, 3, 7,  2, 7, 6,
    };
    const struct mesh rmesh = {
        .verts = { .v = rverts, .len = array_len(rverts), .cap = array_len(rverts) },
        .elems = { .v = relems, .len = array_len(relems), .cap = array_len(relems) },
    };

    render_target_begin(rt, rgba_black());
    render_layer lr = render_layer_push(1);
    render_mesh(lr, &rmesh, (struct render_mesh_opts) { .edge_aa = true });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image rimg = render_target_read(rt);
    require(!image_is_nil(rimg));
    engine_check_px(test_loc_here(), &rimg, 14, 32, rgba_black(), 0);
    engine_check_px(test_loc_here(), &rimg, 32, 32, white, 0);
    engine_check_px(test_loc_here(), &rimg, 50, 32, rgba_black(), 0);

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
    engine_check_px(test_loc_here(), &img, 14, 16, exp_over, 2);

    // 2. Add: src + dst
    float add_l[4] = {0};
    rgba_to_linear_premul(c_add, add_l);
    const struct rgba exp_add = make_rgba(
            linear_to_srgb_u8(add_l[0] + bg_l[0]),
            linear_to_srgb_u8(add_l[1] + bg_l[1]),
            linear_to_srgb_u8(add_l[2] + bg_l[2]),
            255);
    engine_check_px(test_loc_here(), &img, 38, 16, exp_add, 2);

    // 3. Mul: dst * src + dst * (1 - src.a)
    float mul_l[4] = {0};
    rgba_to_linear_premul(c_mul, mul_l);
    const struct rgba exp_mul = make_rgba(
            linear_to_srgb_u8(bg_l[0] * mul_l[0]),
            linear_to_srgb_u8(bg_l[1] * mul_l[1]),
            linear_to_srgb_u8(bg_l[2] * mul_l[2]),
            255);
    engine_check_px(test_loc_here(), &img, 62, 16, exp_mul, 2);

    // 4. Erase: dst * (1 - src.a) -> transparent nil
    engine_check_px(test_loc_here(), &img, 86, 16, rgba_nil(), 0);

    // 5. Copy: overwrites dst RGBA including semi-transparent alpha
    engine_check_px(test_loc_here(), &img, 110, 16, c_copy, 2);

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
    engine_check_px(test_loc_here(), &img_lm, 40, 32, make_rgba(255, 255, 255, 255), 0);

    locus_cleanup(image_free) struct image img = render_target_read(outer);
    require(!image_is_nil(img));

    float tint_l = srgb_u8_to_linear(188);
    const struct rgba exp_corner = make_rgba(
            linear_to_srgb_u8(srgb_u8_to_linear(corner.r) * tint_l),
            linear_to_srgb_u8(srgb_u8_to_linear(corner.g) * tint_l),
            linear_to_srgb_u8(srgb_u8_to_linear(corner.b) * tint_l),
            255);
    engine_check_px(test_loc_here(), &img, 8, 8, exp_corner, 2);

    // Single light: 0.8 * 0.5 * bg; overlapping HDR lights: 1.6 * 0.5 * bg (> clamped 1.0 * 0.5 * bg).
    float bg_l = srgb_u8_to_linear(128);
    float light_l = srgb_u8_to_linear(231);
    uint8_t exp_single = linear_to_srgb_u8(bg_l * light_l * tint_l);
    uint8_t exp_clamped = linear_to_srgb_u8(bg_l * 1.0f * tint_l);
    uint8_t exp_hdr = linear_to_srgb_u8(bg_l * (light_l + light_l) * tint_l);
    expect_gt(exp_hdr, exp_clamped);
    expect_gt(exp_clamped, exp_single);

    engine_check_px(test_loc_here(), &img, 24, 32, make_rgba(exp_single, exp_single, exp_single, 255), 2);
    engine_check_px(test_loc_here(), &img, 40, 32, make_rgba(exp_hdr, exp_hdr, exp_hdr, 255), 2);
    engine_check_px(test_loc_here(), &img, 8, 56, rgba_black(), 0);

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

    // 1. Rotated rect, NaN angle guard, stroke-only rect, and top layer reachability.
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
    // Top layer overwrites layer 0; NaN angle falls back to unrotated.
    render_rect(l, make_rect(12, 76, 20, 20), (struct render_rect_opts) { .fill = red });
    render_rect(l + render_layer_cap - 1, make_rect(12, 76, 20, 20), (struct render_rect_opts) {
        .fill = green, .angle = NAN,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img1 = render_target_read(rt);
    require(!image_is_nil(img1));
    engine_check_px(test_loc_here(), &img1, 32, 16, red, 0);
    engine_check_px(test_loc_here(), &img1, 32, 48, red, 0);
    engine_check_px(test_loc_here(), &img1, 16, 32, blue, 0);
    engine_check_px(test_loc_here(), &img1, 48, 32, blue, 0);
    engine_check_px(test_loc_here(), &img1, 92, 32, blue, 0);
    engine_check_px(test_loc_here(), &img1, 73, 32, green, 0);
    engine_check_px(test_loc_here(), &img1, 110, 32, green, 0);
    engine_check_px(test_loc_here(), &img1, 22, 86, green, 0);

    // 2. Circle hollow ring, stroke-only, and gradient+stroke / alpha-fade+stroke under copy blend.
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
        .center = red, .edge = rgba_alpha(red, 0), .stroke = white, .stroke_width = 3.0f,
        .blend = render_blend_copy,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img2 = render_target_read(rt);
    require(!image_is_nil(img2));
    // Hollow ring: center is background blue, ring is red, outside is blue.
    engine_check_px(test_loc_here(), &img2, 32, 32, blue, 0);
    engine_check_px(test_loc_here(), &img2, 47, 32, red, 0);
    engine_check_px(test_loc_here(), &img2, 56, 32, blue, 0);
    // Stroke-only circle: interior blue, border white.
    engine_check_px(test_loc_here(), &img2, 96, 32, blue, 0);
    engine_check_px(test_loc_here(), &img2, 114, 32, white, 0);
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
    engine_check_px(test_loc_here(), &img2, 50, 96, white, 0);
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
    engine_check_px(test_loc_here(), &img2, 114, 96, white, 0);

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
    engine_check_px(test_loc_here(), &img3, 32, 44, red, 0);
    engine_check_px(test_loc_here(), &img3, 44, 32, rgba_black(), 0);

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

static void t_render_prim_ellipses_and_geom_meshes(void)
{
    engine_test_begin();

    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba white = rgba_white();

    render_layer base = render_layer_push(4);
    const struct render_layer_buf *b0 = &render_active_pass()->buf[base];
    const struct render_layer_buf *b1 = &render_active_pass()->buf[base + 1];
    const struct render_layer_buf *b2 = &render_active_pass()->buf[base + 2];
    const struct render_layer_buf *b3 = &render_active_pass()->buf[base + 3];

    // 1. CPU circle fast-path: rx == ry (solid and circular inner) emits render_quad_circle.
    render_ellipse(base, make_pt(100.5, 200.5), 32.0, 32.0, (struct render_ellipse_opts) {
        .fill = red, .edge = blue, .stroke = white, .stroke_width = 2.0f,
        .inner_rx = 12.0, .inner_ry = 12.0,
    });
    require(expect_eq(b0->quads.len, 1U));
    expect_eq(b0->quads.v[0].meta[2], (uint32_t) render_quad_circle);
    expect_near(b0->quads.v[0].rect[0], 100.5, 1e-4);
    expect_near(b0->quads.v[0].rect[1], 200.5, 1e-4);
    expect_near(b0->quads.v[0].rect[2], 32.0, 1e-4);
    expect_near(b0->quads.v[0].aux0[0], 12.0, 1e-4);
    expect_eq(b0->quads.v[0].meta[3], rgba_pack(white));

    // Circular outer with elliptical inner hole must NOT take circle fast-path.
    render_ellipse(base, make_pt(50.0, 50.0), 30.0, 30.0, (struct render_ellipse_opts) {
        .fill = red, .inner_rx = 18.0, .inner_ry = 8.0,
    });
    require(expect_eq(b0->quads.len, 2U));
    expect_eq(b0->quads.v[1].meta[2], (uint32_t) render_quad_ellipse);

    // 2. ry > rx canonicalization: swaps outer & inner radii and rotates +pi/2.
    render_ellipse(base + 1, make_pt(120.0, 80.0), 15.0, 60.0, (struct render_ellipse_opts) {
        .fill = red, .inner_rx = 6.0, .inner_ry = 24.0, .angle = 0.0f,
    });
    require(expect_eq(b1->quads.len, 1U));
    expect_eq(b1->quads.v[0].meta[2], (uint32_t) render_quad_ellipse);
    expect_near(b1->quads.v[0].rect[2], 60.0, 1e-4);
    expect_near(b1->quads.v[0].rect[3], 15.0, 1e-4);
    expect_near(b1->quads.v[0].aux0[0], 24.0, 1e-4);
    expect_near(b1->quads.v[0].aux0[1], 6.0, 1e-4);
    expect_near(b1->quads.v[0].aux1[0], 0.0, 1e-4); // cos(pi/2)
    expect_near(b1->quads.v[0].aux1[1], 1.0, 1e-4); // sin(pi/2)

    // 3. Guards: non-finite / <= 0 inputs skip or sanitize safely without NaN/Inf.
    render_ellipse(base + 1, make_pt(NAN, 10.0), 20.0, 10.0,
            (struct render_ellipse_opts) { .fill = red });
    render_ellipse(base + 1, make_pt(10.0, INFINITY), 20.0, 10.0,
            (struct render_ellipse_opts) { .fill = red });
    render_ellipse(base + 1, make_pt(10.0, 10.0), 0.0, 10.0,
            (struct render_ellipse_opts) { .fill = red });
    render_ellipse(base + 1, make_pt(10.0, 10.0), 20.0, -5.0,
            (struct render_ellipse_opts) { .fill = red });
    render_ellipse(base + 1, make_pt(10.0, 10.0), INFINITY, 10.0,
            (struct render_ellipse_opts) { .fill = red });
    render_ellipse(base + 1, make_pt(10.0, 10.0), 20.0, 10.0,
            (struct render_ellipse_opts) { .fill = red, .area = make_render_proj(0, 0, -1, 10) });
    expect_eq(b1->quads.len, 1U);

    // Non-finite angle/inner/stroke sanitize to 0 on an otherwise valid ellipse.
    render_ellipse(base + 1, make_pt(10.0, 10.0), 10.0, 20.0, (struct render_ellipse_opts) {
        .fill = red, .stroke = white, .stroke_width = NAN,
        .inner_rx = NAN, .inner_ry = 5.0, .angle = NAN,
    });
    require(expect_eq(b1->quads.len, 2U));
    expect_near(b1->quads.v[1].aux0[0], 0.0, 1e-5);
    expect_near(b1->quads.v[1].aux0[1], 0.0, 1e-5);
    expect_near(b1->quads.v[1].aux0[2], 0.0, 1e-5);
    expect_near(b1->quads.v[1].aux1[0], 0.0, 1e-5);
    expect_near(b1->quads.v[1].aux1[1], 1.0, 1e-5);

    // 4. Poly / mesh staging, nil color rules, UV modes, and guards.
    locus_cleanup(poly_free) struct poly poly = {0};
    poly_add_rect(&poly, 10.0, 20.0, 40.0, 20.0, poly_ring_outer);

    // Nil color with tex == 0 emits nothing; tex != 0 defaults to white.
    render_poly(base + 2, &poly, (struct render_poly_opts) {0});
    expect_eq(b2->verts.len, 0U);
    render_poly(base + 2, &poly, (struct render_poly_opts) { .tex = 7 });
    require(expect_eq(b2->verts.len, 4U));
    require(expect_eq(b2->cmds.len, 1U));
    expect_eq(b2->cmds.v[0].flags, 1U); // mesh_flag_tex only (no edge_aa)
    expect_eq(b2->verts.v[0].rgba, rgba_pack(white));
    // Planar bbox [0..1] UVs: (10,20)->(0,0), (50,40)->(1,1).
    expect_near(b2->verts.v[0].uv[0], 0.0, 1e-5);
    expect_near(b2->verts.v[0].uv[1], 0.0, 1e-5);
    expect_near(b2->verts.v[2].uv[0], 1.0, 1e-5);
    expect_near(b2->verts.v[2].uv[1], 1.0, 1e-5);

    // Rotated tiled UVs (+pi/2 CW in Y-down): (50, 20) rel (10, 20) = (40, 0) -> lx=0, ly=-40.
    render_poly(base + 2, &poly, (struct render_poly_opts) {
        .color = red, .tex = 8,
        .uv = { .x = 10.0, .y = 20.0, .w = 20.0, .h = 10.0, .angle = f32_pi * 0.5f },
    });
    require(expect_eq(b2->verts.len, 8U));
    expect_near(b2->verts.v[5].uv[0], 0.0, 1e-5);
    expect_near(b2->verts.v[5].uv[1], -4.0, 1e-5);

    // Invalid mesh (bad elem index, non-finite vertex, nil color without tex) emits nothing.
    struct mesh_vert bad_verts[] = {
        { .x = 0, .y = 0 }, { .x = 10, .y = 0 }, { .x = 0, .y = 10 },
    };
    uint32_t bad_elems[] = { 0, 1, 99 };
    struct mesh bad_pm = {
        .verts = { .v = bad_verts, .len = 3, .cap = 3 },
        .elems = { .v = bad_elems, .len = 3, .cap = 3 },
    };
    render_mesh(base + 2, &bad_pm, (struct render_mesh_opts) { .color = red });
    expect_eq(b2->verts.len, 8U);
    bad_elems[2] = 2;
    bad_verts[1].x = NAN;
    render_mesh(base + 2, &bad_pm, (struct render_mesh_opts) { .color = red });
    expect_eq(b2->verts.len, 8U);
    bad_verts[1].x = 10.0;
    render_mesh(base + 2, &bad_pm, (struct render_mesh_opts) {0});
    expect_eq(b2->verts.len, 8U);

    // 5. Path / ribbon mesh staging sets edge_aa (flags bit 1) and guards invalid input.
    locus_cleanup(path_free) struct path path = {0};
    path_push(&path, make_pt(10.0, 10.0));
    path_push(&path, make_pt(110.0, 10.0));

    render_path(base + 3, &path, (struct render_path_opts) { .width = 8.0 }); // nil color, no tex
    expect_eq(b3->verts.len, 0U);
    render_path(base + 3, &path, (struct render_path_opts) {
        .tex = 5, .width = 8.0, .tile_len = 16.0,
    });
    expect_gt(b3->verts.len, 0U);
    require(expect_eq(b3->cmds.len, 1U));
    expect_eq(b3->cmds.v[0].flags, 3U); // mesh_flag_tex | mesh_flag_edge_aa

    // alpha_mask sets bit 2 when tex != 0 (ignored when tex == 0), and per-vert color modulates opts.color.
    render_path(base + 3, &path, (struct render_path_opts) {
        .color = make_rgba(200, 100, 50, 255), .tex = 5, .width = 8.0, .alpha_mask = true,
    });
    require(expect_eq(b3->cmds.len, 2U));
    expect_eq(b3->cmds.v[1].flags, 7U); // mesh_flag_tex | mesh_flag_edge_aa | mesh_flag_alpha_mask

    struct mesh_vert mod_verts[] = {
        { .x = 0, .y = 0, .color = rgba_nil() },
        { .x = 10, .y = 0, .color = make_rgba(255, 255, 255, 128) },
        { .x = 0, .y = 10, .color = make_rgba(255, 255, 255, 0) },
    };
    uint32_t mod_elems[] = { 0, 1, 2 };
    const struct mesh mod_mesh = {
        .verts = { .v = mod_verts, .len = 3, .cap = 3 },
        .elems = { .v = mod_elems, .len = 3, .cap = 3 },
    };
    size_t vbase = b2->verts.len;
    render_mesh(base + 2, &mod_mesh, (struct render_mesh_opts) {
        .color = make_rgba(200, 100, 50, 255), .alpha_mask = true,
    });
    require(expect_eq(b2->verts.len, vbase + 3U));
    require(expect_gt(b2->cmds.len, 0U));
    expect_eq(b2->cmds.v[b2->cmds.len - 1].flags, 0U); // alpha_mask ignored without tex
    expect_eq(b2->verts.v[vbase + 0].rgba, rgba_pack(make_rgba(200, 100, 50, 255)));
    expect_eq(b2->verts.v[vbase + 1].rgba, rgba_pack(make_rgba(200, 100, 50, 128)));
    expect_eq(b2->verts.v[vbase + 2].rgba, rgba_pack(make_rgba(200, 100, 50, 0)));

    render_layer_pop();
    render_draw();
    render_clear();

    engine_test_end();
    // Verify render_close() freed internal scratch mesh.
    expect_null(render.scratch.verts.v);
    expect_null(render.scratch.elems.v);
}

static void t_render_ellipse_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(256, 256),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(256, 256),
        .fmt = render_target_fmt_srgb8,
        .samples = 0, // Non-MSAA verifies analytical SDF AA
    });
    require_not_null(rt);

    const struct rgba bg = rgba_black();
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba white = rgba_white();

    // 1. 1:1 circle fast-path, 20:1 rotated ellipse, and 100:1 rotated ellipse.
    render_target_begin(rt, bg);
    render_layer l = render_layer_push(1);

    // 1:1 fast-path at (48, 48), r = 20.
    render_ellipse(l, make_pt(48.0, 48.0), 20.0, 20.0, (struct render_ellipse_opts) {
        .fill = red,
    });

    // 20:1 rotated ellipse at (160, 56), rx = 40, ry = 2, angle = 0.4 rad.
    render_ellipse(l, make_pt(160.0, 56.0), 40.0, 2.0, (struct render_ellipse_opts) {
        .fill = green, .angle = 0.4f,
    });

    // 100:1 rotated ellipse at (128, 170), rx = 100, ry = 1, angle = 0.3 rad.
    render_ellipse(l, make_pt(128.0, 170.0), 100.0, 1.0, (struct render_ellipse_opts) {
        .fill = blue, .angle = 0.3f,
    });

    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img1 = render_target_read(rt);
    require(!image_is_nil(img1));

    // 1:1 fast-path: solid center, AA rim, black outside.
    engine_check_px(test_loc_here(), &img1, 48, 48, red, 0);
    engine_check_px(test_loc_here(), &img1, 80, 48, bg, 0);
    render_check_aa_region(test_loc_here(), &img1, make_rect(24, 24, 48, 48), 0);

    // 20:1 rotated: center and rotated major-axis points lit, off-axis black.
    engine_check_px(test_loc_here(), &img1, 160, 56, green, 0);
    uint32_t gtip_x = (uint32_t) llround(160.0 + 30.0 * cos(0.4));
    uint32_t gtip_y = (uint32_t) llround(56.0 + 30.0 * sin(0.4));
    expect_gt(image_at(&img1, gtip_x, gtip_y)->g, 180);
    engine_check_px(test_loc_here(), &img1, 160, 46, bg, 0);
    render_check_aa_region(test_loc_here(), &img1, make_rect(120, 32, 80, 48), 1);

    // 100:1 rotated: center and far tip (r=92 along 0.3 rad) covered, perpendicular clear.
    expect_gt(image_at(&img1, 128, 170)->b, 200);
    uint32_t btip_x = (uint32_t) llround(128.0 + 92.0 * cos(0.3));
    uint32_t btip_y = (uint32_t) llround(170.0 + 92.0 * sin(0.3));
    expect_gt(image_at(&img1, btip_x, btip_y)->b, 80);
    engine_check_px(test_loc_here(), &img1, 128, 162, bg, 0);
    engine_check_px(test_loc_here(), &img1, 128, 178, bg, 0);

    // 2. Stroked, radial gradient, swapped ry > rx hollow, and mixed hollow ellipses.
    render_target_begin(rt, bg);
    l = render_layer_push(1);

    // Stroked ellipse at (64, 56), rx = 44, ry = 18.
    render_ellipse(l, make_pt(64.0, 56.0), 44.0, 18.0, (struct render_ellipse_opts) {
        .fill = blue, .stroke = white, .stroke_width = 3.0f,
    });

    // Radial fill->edge gradient at (192, 56), rx = 48, ry = 22.
    render_ellipse(l, make_pt(192.0, 56.0), 48.0, 22.0, (struct render_ellipse_opts) {
        .fill = red, .edge = green,
    });

    // Hollow ring with ry > rx canonicalization at (64, 176), rx = 20, ry = 50, inner = (8, 24).
    render_ellipse(l, make_pt(64.0, 176.0), 20.0, 50.0, (struct render_ellipse_opts) {
        .fill = red, .stroke = white, .stroke_width = 2.5f,
        .inner_rx = 8.0, .inner_ry = 24.0,
    });

    // Mixed aspect ratio hollow ring: outer rx > ry (48, 24), inner ry > rx (10, 18).
    render_ellipse(l, make_pt(192.0, 176.0), 48.0, 24.0, (struct render_ellipse_opts) {
        .fill = green, .inner_rx = 10.0, .inner_ry = 18.0,
    });

    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img2 = render_target_read(rt);
    require(!image_is_nil(img2));

    // Stroked ellipse: blue center, white inset rim, black outside.
    engine_check_px(test_loc_here(), &img2, 64, 56, blue, 0);
    engine_check_px(test_loc_here(), &img2, 64, 39, white, 0);
    engine_check_px(test_loc_here(), &img2, 106, 56, white, 0);
    engine_check_px(test_loc_here(), &img2, 64, 34, bg, 0);

    // Radial gradient: center near red (pixel center is +0.5 offset), mid blended, rim near green.
    struct rgba grad_ctr = *image_at(&img2, 192, 56);
    expect_gt(grad_ctr.r, 240);
    expect_lt(grad_ctr.g, 60);
    expect_eq(grad_ctr.b, 0);
    expect_eq(grad_ctr.a, 255);
    struct rgba grad_mid = *image_at(&img2, 216, 56);
    expect_gt(grad_mid.r, 80);
    expect_gt(grad_mid.g, 80);
    struct rgba grad_rim = *image_at(&img2, 238, 56);
    expect_gt(grad_rim.g, 200);
    expect_lt(grad_rim.r, 50);

    // Swapped ry > rx hollow stroked ring: hole center black, vertical & horizontal ring filled,
    // both outer (y=127) and inner (y=151, inset into ring from inner_ry=24) rims stroked white.
    engine_check_px(test_loc_here(), &img2, 64, 176, bg, 0);
    engine_check_px(test_loc_here(), &img2, 64, 140, red, 0);
    engine_check_px(test_loc_here(), &img2, 78, 176, red, 0);
    engine_check_px(test_loc_here(), &img2, 64, 127, white, 2);
    engine_check_px(test_loc_here(), &img2, 64, 151, white, 2);
    engine_check_px(test_loc_here(), &img2, 92, 176, bg, 0);

    // Mixed aspect hollow ring (inner_ry > inner_rx): center black, horizontal ring green,
    // top/bottom thin rim near (192, 176 +- 21) is green, far outside black.
    engine_check_px(test_loc_here(), &img2, 192, 176, bg, 0);
    engine_check_px(test_loc_here(), &img2, 192, 164, bg, 0); // inside inner_ry=18
    engine_check_px(test_loc_here(), &img2, 218, 176, green, 0); // outside inner_rx=10, inside outer_rx=48
    engine_check_px(test_loc_here(), &img2, 192, 155, green, 0); // between inner_ry=18 and outer_ry=24
    engine_check_px(test_loc_here(), &img2, 192, 148, bg, 0);

    // 3. Tiny-radius ellipse and pinhole subnormal/tiny cutout must stay finite (no NaN/black).
    render_target_begin(rt, bg);
    l = render_layer_push(1);

    render_rect(l, make_rect(32, 32, 64, 32), (struct render_rect_opts) { .fill = blue });
    render_ellipse(l, make_pt(48.0, 48.0), 1e-5, 1e-6, (struct render_ellipse_opts) {
        .fill = red,
    });
    render_ellipse(l, make_pt(80.5, 48.5), 1e-5, 1e-6, (struct render_ellipse_opts) {
        .fill = red,
    });

    render_ellipse(l, make_pt(128.0, 128.0), 24.0, 12.0, (struct render_ellipse_opts) {
        .fill = green, .inner_rx = 1e-35, .inner_ry = 0.5e-35,
    });
    render_ellipse(l, make_pt(192.0, 128.0), 24.0, 12.0, (struct render_ellipse_opts) {
        .fill = green, .inner_rx = 1e-40, .inner_ry = 0.5e-40,
    });

    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img3 = render_target_read(rt);
    require(!image_is_nil(img3));

    engine_check_px(test_loc_here(), &img3, 48, 48, blue, 0);
    struct rgba tiny_ctr = *image_at(&img3, 80, 48);
    expect_gt(tiny_ctr.r, 100);
    expect_gt(tiny_ctr.b, 100);
    expect_eq(tiny_ctr.a, 255);

    for (uint32_t y = 122; y < 134; ++y) {
        for (uint32_t x = 114; x < 142; ++x)
            engine_check_px(test_loc_here(), &img3, x, y, green, 0);
        for (uint32_t x = 178; x < 206; ++x)
            engine_check_px(test_loc_here(), &img3, x, y, green, 0);
    }

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_poly_and_path_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = false,
    })));

    const struct rgba bg = rgba_black();
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba green = make_rgba(0, 255, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);
    const struct rgba yellow = make_rgba(255, 255, 0, 255);
    const struct rgba white = rgba_white();

    // 1. 4x MSAA polygon with hole + rotated repeating tiled UVs + planar bbox [0..1] UVs.
    struct render_target *rt_msaa = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
        .samples = 4,
    });
    require_not_null(rt_msaa);

    // 2x2 stripe texture (col 0 = red, col 1 = blue) with repeat in both axes.
    locus_cleanup(image_free) struct image stripe_img = image_new(2, 2);
    require(!image_is_nil(stripe_img));
    *image_at(&stripe_img, 0, 0) = red;
    *image_at(&stripe_img, 1, 0) = blue;
    *image_at(&stripe_img, 0, 1) = red;
    *image_at(&stripe_img, 1, 1) = blue;
    uint32_t stripe_tex = render_tex_alloc(&stripe_img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_repeat,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(stripe_tex, 0U));

    // 2x2 quadrant texture for planar bbox [0..1] UV fit.
    locus_cleanup(image_free) struct image quad_img = image_new(2, 2);
    require(!image_is_nil(quad_img));
    *image_at(&quad_img, 0, 0) = red;
    *image_at(&quad_img, 1, 0) = green;
    *image_at(&quad_img, 0, 1) = blue;
    *image_at(&quad_img, 1, 1) = yellow;
    uint32_t quad_tex = render_tex_alloc(&quad_img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(quad_tex, 0U));

    // Polygon with elliptical hole: outer [8, 64) x [8, 120) with hole at (36, 64) r=(12, 16).
    locus_cleanup(poly_free) struct poly holed = {0};
    poly_add_rect(&holed, 8.0, 8.0, 56.0, 112.0, poly_ring_outer);
    poly_add_ellipse(&holed, make_pt(36.0, 64.0), 12.0, 16.0, 0.0, 0.25, poly_ring_hole);

    // Rotated repeating tile mesh on right half: [72, 120) x [8, 56).
    locus_cleanup(poly_free) struct poly tile_poly = {0};
    poly_add_rect(&tile_poly, 72.0, 8.0, 48.0, 48.0, poly_ring_outer);
    locus_cleanup(mesh_free) struct mesh tile_mesh = {0};
    require(expect(poly_triangulate(&tile_poly, &tile_mesh)));
    mesh_uv(&tile_mesh, (struct mesh_tile) {
        .x = 72.0, .y = 8.0, .w = 16.0, .h = 16.0, .angle = f32_pi * 0.5f,
    });

    // Planar bbox [0..1] mesh on bottom-right: [72, 120) x [72, 120).
    locus_cleanup(poly_free) struct poly bbox_poly = {0};
    poly_add_rect(&bbox_poly, 72.0, 72.0, 48.0, 48.0, poly_ring_outer);
    locus_cleanup(mesh_free) struct mesh bbox_mesh = {0};
    require(expect(poly_triangulate(&bbox_poly, &bbox_mesh)));
    mesh_uv(&bbox_mesh, (struct mesh_tile) {0});

    render_target_begin(rt_msaa, bg);
    render_layer lm = render_layer_push(1);
    render_poly(lm, &holed, (struct render_poly_opts) { .color = green });
    render_mesh(lm, &tile_mesh, (struct render_mesh_opts) { .tex = stripe_tex });
    render_mesh(lm, &bbox_mesh, (struct render_mesh_opts) { .tex = quad_tex });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image msaa_img = render_target_read(rt_msaa);
    require(!image_is_nil(msaa_img));

    // Holed polygon: filled interior, background hole, background exterior.
    engine_check_px(test_loc_here(), &msaa_img, 16, 20, green, 0);
    engine_check_px(test_loc_here(), &msaa_img, 36, 64, bg, 0);
    engine_check_px(test_loc_here(), &msaa_img, 3, 3, bg, 0);

    // Rotated +pi/2 CW repeating vertical stripe -> horizontal red/blue bands repeating along Y.
    engine_check_px(test_loc_here(), &msaa_img, 96, 12, red, 0);
    engine_check_px(test_loc_here(), &msaa_img, 96, 20, blue, 0);
    engine_check_px(test_loc_here(), &msaa_img, 96, 28, red, 0);
    engine_check_px(test_loc_here(), &msaa_img, 96, 36, blue, 0);

    // Planar bbox [0..1]: 4 quadrants on [72, 120) x [72, 120).
    engine_check_px(test_loc_here(), &msaa_img, 84, 84, red, 0);
    engine_check_px(test_loc_here(), &msaa_img, 108, 84, green, 0);
    engine_check_px(test_loc_here(), &msaa_img, 84, 108, blue, 0);
    engine_check_px(test_loc_here(), &msaa_img, 108, 108, yellow, 0);

    render_target_free(rt_msaa);
    render_tex_free(stripe_tex);
    render_tex_free(quad_tex);

    // 2. Non-MSAA path & ribbon mesh: repeat X / clamp Y texture + edge_aa + alignments.
    struct render_target *rt_path = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
        .samples = 0,
    });
    require_not_null(rt_path);

    uint32_t path_tex = render_tex_alloc(&quad_img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_clamp,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(path_tex, 0U));

    locus_cleanup(path_free) struct path p_center = {0};
    path_push(&p_center, make_pt(16.0, 28.0));
    path_push(&p_center, make_pt(112.0, 28.0));

    locus_cleanup(path_free) struct path p_left = {0};
    path_push(&p_left, make_pt(16.0, 72.0));
    path_push(&p_left, make_pt(112.0, 72.0));

    locus_cleanup(path_free) struct path p_right = {0};
    path_push(&p_right, make_pt(16.0, 100.0));
    path_push(&p_right, make_pt(112.0, 100.0));

    locus_cleanup(mesh_free) struct mesh pm_right = {0};
    path_extrude(&p_right, (struct path_extrude_opts) {
        .width = 12.0, .align = path_align_right,
    }, &pm_right);

    render_target_begin(rt_path, bg);
    render_layer lp = render_layer_push(1);
    render_path(lp, &p_center, (struct render_path_opts) {
        .tex = path_tex, .width = 16.0, .tile_len = 16.0, .align = path_align_center,
    });
    render_path(lp, &p_left, (struct render_path_opts) {
        .color = white, .width = 12.0, .align = path_align_left,
    });
    render_mesh(lp, &pm_right, (struct render_mesh_opts) {
        .color = green,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image path_img = render_target_read(rt_path);
    require(!image_is_nil(path_img));

    // Centered textured path repeats horizontally every 16 px; top half row 0, bottom half row 1.
    engine_check_px(test_loc_here(), &path_img, 20, 24, red, 0);
    engine_check_px(test_loc_here(), &path_img, 28, 24, green, 0);
    engine_check_px(test_loc_here(), &path_img, 36, 24, red, 0);
    engine_check_px(test_loc_here(), &path_img, 44, 24, green, 0);
    engine_check_px(test_loc_here(), &path_img, 20, 32, blue, 0);
    engine_check_px(test_loc_here(), &path_img, 28, 32, yellow, 0);
    engine_check_px(test_loc_here(), &path_img, 36, 32, blue, 0);

    // One-sided path_align_left (+n_left = -Y): above y=72 is filled, below y=72 is bg,
    // and boundary pixels (y=60, y=71) exhibit smooth fwidth() edge_aa.
    engine_check_px(test_loc_here(), &path_img, 64, 66, white, 0);
    engine_check_px(test_loc_here(), &path_img, 64, 76, bg, 0);
    struct rgba edge_top = *image_at(&path_img, 64, 60);
    struct rgba edge_bot = *image_at(&path_img, 64, 71);
    expect_gt(edge_top.r, 10);
    expect_lt(edge_top.r, 245);
    expect_gt(edge_bot.r, 10);
    expect_lt(edge_bot.r, 245);

    // One-sided path_align_right (-n_left = +Y): below y=100 is filled, above y=100 is bg.
    engine_check_px(test_loc_here(), &path_img, 64, 106, green, 0);
    engine_check_px(test_loc_here(), &path_img, 64, 96, bg, 0);

    render_target_free(rt_path);
    render_tex_free(path_tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_alpha_mask_and_mesh_mod_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 64),
        .no_msaa = true,
    })));

    // 2x1 texture: left texel opaque dark blue-gray, right texel fully transparent.
    locus_cleanup(image_free) struct image mask_img = image_new(2, 1);
    require(!image_is_nil(mask_img));
    const struct rgba dark_rgb = make_rgba(20, 30, 40, 255);
    const struct rgba trans_rgb = make_rgba(255, 255, 255, 0);
    *image_at(&mask_img, 0, 0) = dark_rgb;
    *image_at(&mask_img, 1, 0) = trans_rgb;

    uint32_t tex = render_tex_alloc(&mask_img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_clamp,
        .wrap_y = render_wrap_clamp,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 64),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba wash_tint = make_rgba(255, 160, 32, 255);
    const struct rgba mesh_tint = make_rgba(32, 220, 255, 255);

    // Quad 0..32: render_tex with alpha_mask=true -> bright wash_tint on opaque half, black on transparent half.
    // Quad 32..64: render_tex with alpha_mask=false -> darkened dark_rgb * wash_tint on opaque half.
    // Mesh 64..96 (opaque half only, u in [0, 0.4]): per-vert alpha (nil, 128, 0) * mesh_tint + alpha_mask=true.
    // Mesh 96..128 (full UV u in [0, 1]): alpha_mask=true -> mesh_tint on opaque half, black on transparent half.
    struct mesh_vert mverts_mod[] = {
        { .x = 64.0, .y = 0.0,  .u = 0.0f, .v = 0.0f, .color = rgba_nil() },
        { .x = 96.0, .y = 0.0,  .u = 0.4f, .v = 0.0f, .color = rgba_nil() },
        { .x = 96.0, .y = 24.0, .u = 0.4f, .v = 1.0f, .color = rgba_nil() },
        { .x = 64.0, .y = 24.0, .u = 0.0f, .v = 1.0f, .color = rgba_nil() },

        { .x = 64.0, .y = 24.0, .u = 0.0f, .v = 0.0f, .color = make_rgba(255, 255, 255, 128) },
        { .x = 96.0, .y = 24.0, .u = 0.4f, .v = 0.0f, .color = make_rgba(255, 255, 255, 128) },
        { .x = 96.0, .y = 44.0, .u = 0.4f, .v = 1.0f, .color = make_rgba(255, 255, 255, 128) },
        { .x = 64.0, .y = 44.0, .u = 0.0f, .v = 1.0f, .color = make_rgba(255, 255, 255, 128) },

        { .x = 64.0, .y = 44.0, .u = 0.0f, .v = 0.0f, .color = make_rgba(255, 255, 255, 0) },
        { .x = 96.0, .y = 44.0, .u = 0.4f, .v = 0.0f, .color = make_rgba(255, 255, 255, 0) },
        { .x = 96.0, .y = 64.0, .u = 0.4f, .v = 1.0f, .color = make_rgba(255, 255, 255, 0) },
        { .x = 64.0, .y = 64.0, .u = 0.0f, .v = 1.0f, .color = make_rgba(255, 255, 255, 0) },
    };
    uint32_t melems_mod[] = {
        0, 1, 2,  0, 2, 3,
        4, 5, 6,  4, 6, 7,
        8, 9, 10, 8, 10, 11,
    };
    const struct mesh mesh_mod = {
        .verts = { .v = mverts_mod, .len = array_len(mverts_mod), .cap = array_len(mverts_mod) },
        .elems = { .v = melems_mod, .len = array_len(melems_mod), .cap = array_len(melems_mod) },
    };

    struct mesh_vert mverts_split[] = {
        { .x = 96.0,  .y = 0.0,  .u = 0.0f, .v = 0.0f, .color = rgba_nil() },
        { .x = 128.0, .y = 0.0,  .u = 1.0f, .v = 0.0f, .color = rgba_nil() },
        { .x = 128.0, .y = 64.0, .u = 1.0f, .v = 1.0f, .color = rgba_nil() },
        { .x = 96.0,  .y = 64.0, .u = 0.0f, .v = 1.0f, .color = rgba_nil() },
    };
    uint32_t melems_split[] = { 0, 1, 2, 0, 2, 3 };
    const struct mesh mesh_split = {
        .verts = { .v = mverts_split, .len = array_len(mverts_split), .cap = array_len(mverts_split) },
        .elems = { .v = melems_split, .len = array_len(melems_split), .cap = array_len(melems_split) },
    };

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_tex(l, tex, make_rect(0, 0, 32, 64), (struct render_tex_opts) {
        .tint = wash_tint, .alpha_mask = true,
    });
    render_tex(l, tex, make_rect(32, 0, 32, 64), (struct render_tex_opts) {
        .tint = wash_tint, .alpha_mask = false,
    });
    render_mesh(l, &mesh_mod, (struct render_mesh_opts) {
        .color = mesh_tint, .tex = tex, .alpha_mask = true,
    });
    render_mesh(l, &mesh_split, (struct render_mesh_opts) {
        .color = mesh_tint, .tex = tex, .alpha_mask = true,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img = render_target_read(rt);
    require(!image_is_nil(img));

    // render_tex alpha_mask=true vs false.
    engine_check_px(test_loc_here(), &img, 8, 32, wash_tint, 1);
    engine_check_px(test_loc_here(), &img, 24, 32, rgba_black(), 0);
    struct rgba normal_px = *image_at(&img, 40, 32);
    expect_lt(normal_px.r, 30);

    // render_mesh alpha_mask=true + per-vertex alpha modulation.
    engine_check_px(test_loc_here(), &img, 80, 12, mesh_tint, 1);
    struct rgba half_px = *image_at(&img, 80, 34);
    expect_gt(half_px.g, 100);
    expect_lt(half_px.g, 200);
    expect_gt(half_px.b, 140);
    expect_lt(half_px.b, 230);
    engine_check_px(test_loc_here(), &img, 80, 54, rgba_black(), 0);

    // render_mesh alpha_mask=true masks out tex.a == 0 half.
    engine_check_px(test_loc_here(), &img, 104, 32, mesh_tint, 1);
    engine_check_px(test_loc_here(), &img, 120, 32, rgba_black(), 0);

    // render_path(.alpha_mask = true) sets u_flags == 7u (tex | edge_aa | alpha_mask) in GL.
    locus_cleanup(path_free) struct path p_mask = {0};
    path_push(&p_mask, make_pt(0.0, 32.0));
    path_push(&p_mask, make_pt(128.0, 32.0));

    render_target_begin(rt, rgba_black());
    render_layer lp = render_layer_push(1);
    render_path(lp, &p_mask, (struct render_path_opts) {
        .color = mesh_tint,
        .tex = tex,
        .width = 32.0,
        .tile_len = 128.0,
        .alpha_mask = true,
    });
    require(expect_eq(render_active_pass()->buf[lp].cmds.len, 1U));
    expect_eq(render_active_pass()->buf[lp].cmds.v[0].flags, 7U);
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image img_path = render_target_read(rt);
    require(!image_is_nil(img_path));
    engine_check_px(test_loc_here(), &img_path, 32, 32, mesh_tint, 1);
    engine_check_px(test_loc_here(), &img_path, 96, 32, rgba_black(), 0);
    engine_check_px(test_loc_here(), &img_path, 32, 8, rgba_black(), 0);

    render_target_free(rt);
    render_tex_free(tex);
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

static void render_fuzz_check_layer(
        struct test_loc loc, render_layer l, const struct render_layer_buf *buf)
{
    test_scope_push(loc, "layer=%u", l);

    for (size_t i = 0; i < buf->quads.len; ++i) {
        const struct gpu_quad *q = &buf->quads.v[i];
        for (size_t k = 0; k < 4; ++k) {
            expect_f(isfinite(q->rect[k]), "quad=%zu rect[%zu]=%g", i, k, q->rect[k]);
            expect_f(isfinite(q->aux0[k]), "quad=%zu aux0[%zu]=%g", i, k, q->aux0[k]);
            expect_f(isfinite(q->aux1[k]), "quad=%zu aux1[%zu]=%g", i, k, q->aux1[k]);
        }
    }

    for (size_t i = 0; i < buf->verts.len; ++i) {
        const struct gpu_mesh_vert *v = &buf->verts.v[i];
        expect(isfinite(v->pos[0]));
        expect(isfinite(v->pos[1]));
        expect(isfinite(v->uv[0]));
        expect(isfinite(v->uv[1]));
        expect(isfinite(v->edge));
        expect(isfinite(v->q));
    }

    expect_eq(buf->elems.len % 3, 0U);
    for (size_t i = 0; i < buf->elems.len; ++i)
        expect_lt(buf->elems.v[i], buf->verts.len);

    uint32_t next_quad_off = 0;
    uint32_t next_elem_off = 0;
    for (size_t i = 0; i < buf->cmds.len; ++i) {
        const struct render_cmd *cmd = &buf->cmds.v[i];
        expect_gt(cmd->count, 0U);
        expect_lt(cmd->blend, render_blend_len);
        if (cmd->has_clip) {
            expect_gt(cmd->clip.w, 0);
            expect_gt(cmd->clip.h, 0);
        }

        if (cmd->kind == render_cmd_mesh) {
            expect_eq(cmd->offset, next_elem_off);
            expect_eq(cmd->count % 3, 0U);
            expect_le((uint64_t) cmd->offset + cmd->count, (uint64_t) buf->elems.len);
            next_elem_off += cmd->count;
        }
        else {
            expect(cmd->kind == render_cmd_quad_prim
                    || cmd->kind == render_cmd_quad_tex
                    || cmd->kind == render_cmd_quad_font
                    || cmd->kind == render_cmd_light_composite);
            expect_eq(cmd->offset, next_quad_off);
            expect_le((uint64_t) cmd->offset + cmd->count, (uint64_t) buf->quads.len);
            next_quad_off += cmd->count;
        }

        if (i > 0) {
            const struct render_cmd *prev = &buf->cmds.v[i - 1];
            bool same = prev->kind == cmd->kind
                && prev->blend == cmd->blend
                && prev->flags == cmd->flags
                && prev->texture == cmd->texture
                && prev->texture2 == cmd->texture2
                && prev->has_clip == cmd->has_clip
                && (!cmd->has_clip || rect_eq(prev->clip, cmd->clip));
            expect_f(!same, "uncoalesced cmds %zu & %zu (kind=%u)", i - 1, i, cmd->kind);
        }
    }

    expect_eq(next_quad_off, (uint32_t) buf->quads.len);
    expect_eq(next_elem_off, (uint32_t) buf->elems.len);
    test_scope_pop();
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

    for (size_t i = 0; i < pass->clip.len; ++i) {
        const struct rect *c = &pass->clip.stack[i];
        expect_ge(c->w, 0);
        expect_ge(c->h, 0);
        if (i == 0) continue;

        const struct rect *p = &pass->clip.stack[i - 1];
        if (c->w > 0) {
            expect_ge(c->x, p->x);
            expect_le((uint64_t) c->x - (uint64_t) p->x + (uint64_t) c->w, (uint64_t) p->w);
        }
        if (c->h > 0) {
            expect_ge(c->y, p->y);
            expect_le((uint64_t) c->y - (uint64_t) p->y + (uint64_t) c->h, (uint64_t) p->h);
        }
    }

    for (render_layer l = 0; l < render_layer_cap; ++l)
        render_fuzz_check_layer(loc, l, &pass->buf[l]);

    test_scope_pop();
}

static void render_fuzz_check_clean_clear(struct test_loc loc)
{
    test_scope_push(loc, "post_clear");
    expect_eq(render.pass_idx, 0U);
    for (size_t p = 0; p < render_pass_cap; ++p)
        expect_null(render.passes[p].target);

    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->layers.top, 0U);
    expect_eq(pass->layers.max, 0U);
    expect_eq(pass->layers.len, 0U);
    expect_eq(pass->clip.len, 0U);
    expect_eq(pass->proj.len, 0U);
    for (render_layer l = 0; l < render_layer_cap; ++l)
        render_check_layer_empty(loc, l);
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

    render_draw();
    char err[512] = {0};
    size_t err_len = test_stderr_read(err, sizeof(err));
    expect_eq_f(err_len, 0U, "unexpected stderr: %s", err);

    // Idempotent double-render must leave buffers, stacks, and stderr clean.
    render_fuzz_check_invariants(loc, s);
    render_draw();
    err_len = test_stderr_read(err, sizeof(err));
    expect_eq_f(err_len, 0U, "unexpected stderr on 2nd draw: %s", err);
    render_fuzz_check_invariants(loc, s);

    if (!clear) return;

    render_clear();
    s->layer_max = 0;
    render_fuzz_check_clean_clear(loc);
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
        .dash = {
            .len = render_fuzz_f32(fz),
            .gap = render_fuzz_f32(fz),
            .phase = render_fuzz_f32(fz),
        },
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_checker(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    render_checker((render_layer) l, render_fuzz_rect(fz), (struct render_checker_opts) {
        .a = render_fuzz_rgba(fz),
        .b = render_fuzz_rgba(fz),
        .stroke = render_fuzz_rgba(fz),
        .cell = render_fuzz_f32(fz),
        .radius = render_fuzz_f32(fz),
        .stroke_width = render_fuzz_f32(fz),
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_grid(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    static constexpr enum render_grid_style styles[] = {
        render_grid_solid, render_grid_dashed, render_grid_dots, render_grid_crosshair,
    };
    render_grid((render_layer) l, render_fuzz_rect(fz), (struct render_grid_opts) {
        .color = render_fuzz_rgba(fz),
        .origin = make_pt(render_fuzz_f64(fz), render_fuzz_f64(fz)),
        .step = render_fuzz_f64(fz),
        .width = render_fuzz_f32(fz),
        .mark = render_fuzz_f32(fz),
        .style = styles[test_fuzz_index(fz, array_len(styles))],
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
        .dash = {
            .len = render_fuzz_f32(fz),
            .gap = render_fuzz_f32(fz),
            .phase = render_fuzz_f32(fz),
        },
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
                .dash = {
                    .len = render_fuzz_f32(fz),
                    .gap = render_fuzz_f32(fz),
                    .phase = render_fuzz_f32(fz),
                },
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
        .alpha_mask = test_fuzz_bool(fz),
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

    struct mesh_vert verts[8] = { 0 };
    uint32_t elems[12] = { 0 };

    size_t vert_len = (size_t) test_fuzz_range(fz, 1, array_len(verts));
    for (size_t i = 0; i < vert_len; ++i) {
        verts[i] = (struct mesh_vert) {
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

    struct mesh_vert *vptr = test_fuzz_chance(fz, 1, 16) ? nullptr : verts;
    uint32_t *eptr = test_fuzz_chance(fz, 1, 16) ? nullptr : elems;
    size_t vlen = test_fuzz_chance(fz, 1, 16) ? 0 : vert_len;
    const struct mesh mesh = {
        .verts = { .v = vptr, .len = vlen, .cap = vlen },
        .elems = { .v = eptr, .len = elem_len, .cap = elem_len },
        .edge_aa = test_fuzz_bool(fz),
    };

    render_mesh((render_layer) l, test_fuzz_chance(fz, 1, 16) ? nullptr : &mesh,
            (struct render_mesh_opts) {
                .color = render_fuzz_rgba(fz),
                .tex = test_fuzz_bool(fz) ? (uint32_t) test_fuzz_range(fz, 1, 4) : 0,
                .edge_aa = test_fuzz_bool(fz),
                .alpha_mask = test_fuzz_bool(fz),
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_ellipse(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    render_ellipse((render_layer) l,
            make_pt(render_fuzz_f64(fz), render_fuzz_f64(fz)),
            render_fuzz_f64(fz), render_fuzz_f64(fz),
            (struct render_ellipse_opts) {
                .fill = render_fuzz_rgba(fz),
                .edge = render_fuzz_rgba(fz),
                .stroke = render_fuzz_rgba(fz),
                .stroke_width = render_fuzz_f32(fz),
                .inner_rx = render_fuzz_f64(fz),
                .inner_ry = render_fuzz_f64(fz),
                .angle = render_fuzz_f32(fz),
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_poly(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    locus_cleanup(poly_free) struct poly poly = {0};
    size_t n = (size_t) test_fuzz_range(fz, 0, 8);
    if (n > 0) {
        poly_begin_ring(&poly, poly_ring_outer);
        for (size_t i = 0; i < n; ++i)
            poly_push(&poly, make_pt(render_fuzz_f64(fz), render_fuzz_f64(fz)));
    }

    render_poly((render_layer) l, test_fuzz_chance(fz, 1, 16) ? nullptr : &poly,
            (struct render_poly_opts) {
                .color = render_fuzz_rgba(fz),
                .tex = test_fuzz_bool(fz) ? (uint32_t) test_fuzz_range(fz, 1, 4) : 0,
                .uv = {
                    .x = render_fuzz_f64(fz),
                    .y = render_fuzz_f64(fz),
                    .w = render_fuzz_f64(fz),
                    .h = render_fuzz_f64(fz),
                    .angle = render_fuzz_f32(fz),
                },
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_path(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    locus_cleanup(path_free) struct path path = {
        .closed = test_fuzz_bool(fz),
    };
    size_t n = (size_t) test_fuzz_range(fz, 0, 8);
    for (size_t i = 0; i < n; ++i)
        path_push(&path, make_pt(render_fuzz_f64(fz), render_fuzz_f64(fz)));

    static constexpr enum path_join joins[] = {
        path_join_miter, path_join_bevel, path_join_round,
    };
    static constexpr enum path_cap caps[] = {
        path_cap_butt, path_cap_square, path_cap_round,
    };
    static constexpr enum path_align aligns[] = {
        path_align_center, path_align_left, path_align_right,
    };

    render_path((render_layer) l, test_fuzz_chance(fz, 1, 16) ? nullptr : &path,
            (struct render_path_opts) {
                .color = render_fuzz_rgba(fz),
                .tex = test_fuzz_bool(fz) ? (uint32_t) test_fuzz_range(fz, 1, 4) : 0,
                .width = render_fuzz_f64(fz),
                .miter_limit = render_fuzz_f64(fz),
                .tol = render_fuzz_f64(fz),
                .tile_len = render_fuzz_f64(fz),
                .join = joins[test_fuzz_index(fz, array_len(joins))],
                .cap = caps[test_fuzz_index(fz, array_len(caps))],
                .align = aligns[test_fuzz_index(fz, array_len(aligns))],
                .alpha_mask = test_fuzz_bool(fz),
                .blend = render_fuzz_blend(fz),
                .area = render_fuzz_proj(fz, true),
            });
}

static void render_fuzz_op_icon(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    static constexpr enum icon_style styles[] = {
        icon_style_outline, icon_style_filled, icon_style_len,
    };
    enum icon_id id = test_fuzz_chance(fz, 1, 5)
        ? (test_fuzz_bool(fz) ? icon_nil : icon_len)
        : (enum icon_id) test_fuzz_range(fz, 1, icon_len - 1);
    enum icon_style style = styles[test_fuzz_index(fz, array_len(styles))];

    (void) icon_lookup(id, style, test_fuzz_irange(fz, -4, 96));
    render_icon((render_layer) l, id, render_fuzz_rect(fz), (struct render_icon_opts) {
        .style = style,
        .tint = render_fuzz_rgba(fz),
        .angle = render_fuzz_f32(fz),
        .flip_x = test_fuzz_bool(fz),
        .flip_y = test_fuzz_bool(fz),
        .blend = render_fuzz_blend(fz),
        .area = render_fuzz_proj(fz, true),
    });
}

static void render_fuzz_op_tex_alloc(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    uint32_t w = (uint32_t) test_fuzz_range(fz, 1, 16);
    uint32_t h = (uint32_t) test_fuzz_range(fz, 1, 16);
    locus_cleanup(image_free) struct image img = image_new(w, h);
    require(!image_is_nil(img));

    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x)
            *image_at(&img, x, y) = render_fuzz_rgba(fz);
    }

    static constexpr enum render_wrap wraps[] = {
        render_wrap_clamp, render_wrap_repeat, render_wrap_mirror,
    };
    static constexpr enum render_filter filters[] = {
        render_filter_linear, render_filter_nearest,
    };
    uint32_t tex = render_tex_alloc(&img, (struct render_tex_alloc_opts) {
        .wrap_x = wraps[test_fuzz_index(fz, array_len(wraps))],
        .wrap_y = wraps[test_fuzz_index(fz, array_len(wraps))],
        .filter = filters[test_fuzz_index(fz, array_len(filters))],
        .linear_color = test_fuzz_bool(fz),
        .no_mipmaps = test_fuzz_bool(fz),
    });
    expect_ne(tex, 0U);

    int l = render_fuzz_pick_layer(fz, s);
    if (l >= 0) {
        render_tex((render_layer) l, tex, render_fuzz_rect(fz), (struct render_tex_opts) {
            .tint = render_fuzz_rgba(fz),
            .blend = render_fuzz_blend(fz),
            .area = render_fuzz_proj(fz, true),
        });
    }

    render_tex_free(tex);
    render_tex_free(0);
}

static void render_fuzz_op_target(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    static constexpr enum render_target_fmt fmts[] = {
        render_target_fmt_srgb8, render_target_fmt_rgba8,
        render_target_fmt_rgba16f, render_target_fmt_r8,
    };

    struct dim vp = make_dim(test_fuzz_irange(fz, 1, 256), test_fuzz_irange(fz, 1, 256));
    struct rect area = test_fuzz_bool(fz)
        ? rect_nil()
        : make_rect(test_fuzz_irange(fz, -50, 50), test_fuzz_irange(fz, -50, 50),
                    test_fuzz_irange(fz, 1, 256), test_fuzz_irange(fz, 1, 256));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = vp,
        .area = area,
        .scale = { test_fuzz_bool(fz) ? 2.0f : 1.0f, test_fuzz_bool(fz) ? 2.0f : 1.0f },
        .fmt = fmts[test_fuzz_index(fz, array_len(fmts))],
        .samples = test_fuzz_bool(fz) ? 4 : 0,
        .stencil = test_fuzz_bool(fz),
    });
    require_not_null(rt);
    expect_eq(render_target_viewport(rt).w, vp.w);
    expect_eq(render_target_viewport(rt).h, vp.h);
    expect_ne(render_target_tex(rt), 0U);

    if (render.pass_idx + 1 < render_pass_cap) {
        render_target_begin(rt, render_fuzz_rgba(fz));
        expect_eq(engine_viewport().w, vp.w);
        expect_eq(engine_viewport().h, vp.h);
        render_layer tl = render_layer_push(1);
        render_rect(tl, make_rect(0, 0, 16, 16), (struct render_rect_opts) {
            .fill = render_fuzz_rgba(fz),
        });
        render_layer_pop();
        render_target_end();
    }

    struct dim vp2 = make_dim(test_fuzz_irange(fz, 1, 256), test_fuzz_irange(fz, 1, 256));
    render_target_resize(rt, vp2, rect_nil());
    expect_eq(render_target_viewport(rt).w, vp2.w);
    expect_eq(render_target_viewport(rt).h, vp2.h);
    expect(rect_eq(render_target_area(rt), make_rect(0, 0, vp2.w, vp2.h)));

    locus_cleanup(image_free) struct image read = render_target_read(rt);
    expect(image_is_nil(read));

    int l = render_fuzz_pick_layer(fz, s);
    if (l >= 0) {
        render_target_draw((render_layer) l, rt, render_fuzz_rect(fz), (struct render_tex_opts) {
            .tint = render_fuzz_rgba(fz),
            .blend = render_fuzz_blend(fz),
            .area = render_fuzz_proj(fz, true),
        });
    }

    render_target_free(rt);
    render_target_free(nullptr);
}

static void render_fuzz_op_zero_clip(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0 || s->clip_depth >= render_clip_cap) return;

    const struct render_layer_buf *buf = &render_active_pass()->buf[l];
    size_t q0 = buf->quads.len, v0 = buf->verts.len, e0 = buf->elems.len, c0 = buf->cmds.len;

    struct rect empty = make_rect(10, 10, 0, 20);
    switch (test_fuzz_range(fz, 0, 2))
    {
    case 0: { empty = make_rect(10, 10, 0, 20); break; }
    case 1: { empty = make_rect(10, 10, 20, -4); break; }
    default:
    {
        if (s->clip_depth == 0) {
            empty = make_rect(10, 10, 0, 0);
        }
        else {
            const struct rect p = render_active_pass()->clip.stack[s->clip_depth - 1];
            unit end_x = 0;
            if (p.x > INT64_MIN + 20)
                empty = make_rect(p.x - 20, p.y, 10, 10);
            else if (!ckd_add(&end_x, p.x, p.w) && end_x <= INT64_MAX - 20)
                empty = make_rect(end_x + 10, p.y, 10, 10);
            else
                empty = make_rect(10, 10, 0, 0);
        }
        break;
    }
    }

    render_clip_push(empty);

    const struct rgba white = rgba_white();
    render_rect((render_layer) l, make_rect(0, 0, 100, 100),
            (struct render_rect_opts) { .fill = white });
    render_checker((render_layer) l, make_rect(0, 0, 100, 100),
            (struct render_checker_opts) { .a = white, .b = rgba_black(), .cell = 8.0f });
    render_grid((render_layer) l, make_rect(0, 0, 100, 100),
            (struct render_grid_opts) { .color = white, .step = 16.0, .width = 1.0f });
    render_line((render_layer) l, (struct line) { make_pos(0, 0), make_pos(40, 40) },
            (struct render_line_opts) { .a_fg = white, .width = 2.0f });
    render_circle((render_layer) l, make_pos(20, 20), 12.0,
            (struct render_circle_opts) { .center = white });
    render_ellipse((render_layer) l, make_pt(20.0, 20.0), 12.0, 8.0,
            (struct render_ellipse_opts) { .fill = white });
    render_tex((render_layer) l, 1, make_rect(0, 0, 32, 32),
            (struct render_tex_opts) { .tint = white });
    render_text((render_layer) l, make_font(font_face_ui, 14), make_pos(0, 0), str_lit("xy"),
            (struct render_text_opts) { .fg = white });
    render_icon((render_layer) l, icon_sun, make_rect(0, 0, 24, 24),
            (struct render_icon_opts) {0});

    struct mesh_vert mv[] = {
        { .x = 0.0, .y = 0.0, .color = white },
        { .x = 10.0, .y = 0.0, .color = white },
        { .x = 0.0, .y = 10.0, .color = white },
    };
    uint32_t me[] = { 0, 1, 2 };
    const struct mesh m = {
        .verts = { .v = mv, .len = array_len(mv), .cap = array_len(mv) },
        .elems = { .v = me, .len = array_len(me), .cap = array_len(me) },
    };
    render_mesh((render_layer) l, &m, (struct render_mesh_opts) { .color = white });

    render_clip_pop();

    expect_eq(buf->quads.len, q0);
    expect_eq(buf->verts.len, v0);
    expect_eq(buf->elems.len, e0);
    expect_eq(buf->cmds.len, c0);
}

static void render_fuzz_op_viewport(
        struct test_fuzz *fz, struct render_fuzz_state *)
{
    static const struct
    {
        struct dim win, vp;
        struct engine_scale scale;
    } presets[] = {
        { { 1280, 800 }, { 1280, 800 }, { 1.0f, 1.0f } },
        { { 1280, 800 }, { 2560, 1600 }, { 2.0f, 2.0f } },
        { { 1280, 800 }, { 1920, 1200 }, { 1.5f, 1.5f } },
        { { 640, 400 },  { 1920, 800 }, { 3.0f, 2.0f } },
        { { 64, 64 },    { 64, 64 },    { 1.0f, 1.0f } },
        { { 1, 1 },      { 1, 1 },      { 1.0f, 1.0f } },
        { { 0, 0 },      { 0, 0 },      { 1.0f, 1.0f } },
        { { 1280, 800 }, { 0, 800 },    { 1.0f, 1.0f } },
        { { 0, 800 },    { 640, 400 },  { 1.0f, 1.0f } },
    };

    auto vp = &presets[test_fuzz_index(fz, array_len(presets))];
    test_set_window(vp->win, vp->vp, vp->scale);
}

static void render_fuzz_op_burst(
        struct test_fuzz *fz, struct render_fuzz_state *s)
{
    int l = render_fuzz_pick_layer(fz, s);
    if (l < 0) return;

    size_t count = (size_t) test_fuzz_range(fz, 40, 72);
    const struct rgba white = rgba_white();
    struct mesh_vert mv[] = {
        { .x = 0.0, .y = 0.0, .color = white },
        { .x = 12.0, .y = 0.0, .color = white },
        { .x = 0.0, .y = 12.0, .color = white },
    };
    uint32_t me[] = { 0, 1, 2 };
    const struct mesh m = {
        .verts = { .v = mv, .len = array_len(mv), .cap = array_len(mv) },
        .elems = { .v = me, .len = array_len(me), .cap = array_len(me) },
    };

    for (size_t i = 0; i < count; ++i) {
        if ((i & 1U) == 0 && s->clip_depth < render_clip_cap) {
            render_clip_push(make_rect((unit) i, 0, 400, 400));
            render_rect((render_layer) l, make_rect((unit) i, 0, 20, 20),
                    (struct render_rect_opts) { .fill = white });
            render_clip_pop();
        }
        else if ((i % 3U) == 0) {
            render_mesh((render_layer) l, &m, (struct render_mesh_opts) { .color = white });
        }
        else {
            render_circle((render_layer) l, make_pos((unit) i * 4, 20), 8.0,
                    (struct render_circle_opts) { .center = white });
        }
    }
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

static void render_fuzz_check_teardown(struct test_loc loc)
{
    test_scope_push(loc, "post_teardown");
    expect(!engine_initialized());
    expect(!engine_has_gl());
    expect(!engine_is_headless());
    expect_eq(render.pass_idx, 0U);
    expect_null(render.scratch.verts.v);
    expect_null(render.scratch.elems.v);
    for (size_t p = 0; p < render_pass_cap; ++p) {
        for (render_layer l = 0; l < render_layer_cap; ++l) {
            const struct render_layer_buf *buf = &render.passes[p].buf[l];
            expect_null(buf->quads.v);
            expect_null(buf->verts.v);
            expect_null(buf->elems.v);
            expect_null(buf->cmds.v);
        }
    }
    test_scope_pop();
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
        { 2, "checker",        render_fuzz_op_checker },
        { 2, "grid",           render_fuzz_op_grid },
        { 4, "line",           render_fuzz_op_line },
        { 4, "circle",         render_fuzz_op_circle },
        { 4, "ellipse",        render_fuzz_op_ellipse },
        { 3, "poly",           render_fuzz_op_poly },
        { 3, "path",           render_fuzz_op_path },
        { 3, "tex",            render_fuzz_op_tex },
        { 2, "icon",           render_fuzz_op_icon },
        { 2, "tex_alloc",      render_fuzz_op_tex_alloc },
        { 2, "target",         render_fuzz_op_target },
        { 3, "text",           render_fuzz_op_text },
        { 3, "mesh",           render_fuzz_op_mesh },
        { 2, "zero_clip",      render_fuzz_op_zero_clip },
        { 2, "viewport",       render_fuzz_op_viewport },
        { 1, "burst",          render_fuzz_op_burst },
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

        if (fonts.atlas.shelf.y > font_atlas_h / 4) {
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
    render_fuzz_check_teardown(test_loc_here());
}

static void t_render_target_non_gl_stub(void)
{
    engine_test_begin();

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(200, 100),
        .area = make_rect(10, 20, 100, 50),
        .scale = { 2.0f, 2.0f },
        .fmt = render_target_fmt_srgb8,
        .samples = 4,
    });
    require_not_null(rt);
    expect_eq(render_target_viewport(rt).w, 200);
    expect_eq(render_target_viewport(rt).h, 100);
    expect(rect_eq(render_target_area(rt), make_rect(10, 20, 100, 50)));
    expect_ne(render_target_tex(rt), 0U);

    render_target_begin(rt, rgba_black());
    expect_eq(engine_viewport().w, 200);
    expect_eq(engine_viewport().h, 100);
    expect(rect_eq(engine_area(), make_rect(10, 20, 100, 50)));
    render_layer rl = render_layer_push(1);
    render_rect(rl, make_rect(10, 20, 20, 20),
            (struct render_rect_opts) { .fill = rgba_white() });
    render_layer_pop();
    render_target_end();

    expect_eq(engine_viewport().w, 1280);
    expect_eq(engine_viewport().h, 800);

    render_target_resize(rt, make_dim(320, 160), rect_nil());
    expect_eq(render_target_viewport(rt).w, 320);
    expect_eq(render_target_viewport(rt).h, 160);
    expect(rect_eq(render_target_area(rt), make_rect(0, 0, 320, 160)));

    locus_cleanup(image_free) struct image read = render_target_read(rt);
    expect(image_is_nil(read));

    render_layer l = render_layer_push(1);
    render_target_draw(l, rt, make_rect(0, 0, 160, 80), (struct render_tex_opts) {0});
    expect_eq(render_active_pass()->buf[l].cmds.len, 1U);
    render_layer_pop();

    struct render_target *blur_dst = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(160, 80),
        .fmt = render_target_fmt_srgb8,
    });
    struct render_target *blur_scratch = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(160, 80),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(blur_dst);
    require_not_null(blur_scratch);

    render_target_blur(blur_dst, rt, blur_scratch, 0.0f);
    render_target_blur(blur_dst, rt, blur_scratch, 6.0f);
    render_target_blur(blur_dst, blur_dst, blur_scratch, 4.0f);

    render_target_free(blur_scratch);
    render_target_free(blur_dst);
    render_target_free(rt);
    render_target_free(nullptr);
    engine_test_end();
}


static void t_render_dash_and_grid_regressions_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    // 1. Filled dashed circle centered on a pixel center (v_local == (0, 0)):
    //    must guard atan(0, 0) UB and produce finite, valid RGBA16F pixels everywhere.
    struct render_target *hdr_rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(64, 64),
        .area = make_rect(0, 0, 64, 64),
        .fmt = render_target_fmt_rgba16f,
    });
    require_not_null(hdr_rt);

    render_target_begin(hdr_rt, rgba_black());
    {
        render_layer l = render_layer_push(1);
        render_circle(l, make_pos(32, 32), 20.0, (struct render_circle_opts) {
            .center = rgba_white(),
            .dash = { .len = 8.0f, .gap = 8.0f },
            .area = make_render_proj(-0.5, -0.5, 64.0, 64.0),
        });
        render_layer_pop();
    }
    render_target_end();

    float *px_f = mem_alloc(64U * 64U * 4U * sizeof(*px_f));
    glGetTextureImage(
            render_target_tex(hdr_rt), 0, GL_RGBA, GL_FLOAT,
            (GLsizei) (64U * 64U * 4U * sizeof(*px_f)), px_f);
    size_t bad_px = 0;
    for (size_t i = 0; i < 64U * 64U * 4U; ++i) {
        if (!isfinite(px_f[i]) || px_f[i] < -1e-4f || px_f[i] > 1.001f) bad_px++;
    }
    expect_eq(bad_px, 0U);
    // Center pixel (32, 32) hits v_local == (0, 0) cleanly with finite coverage in [0, 1].
    size_t c_idx = ((size_t) (63U - 32U) * 64U + 32U) * 4U;
    expect(isfinite(px_f[c_idx]) && px_f[c_idx] >= 0.0f && px_f[c_idx] <= 1.001f);
    mem_free(px_f);
    render_target_free(hdr_rt);

    // 2. render_grid with huge opposing origin/area values:
    //    separately reduces orig & center mod step_px (preserving phase at 1e308),
    //    rejects overflowing narrowed float coords, and emits zero NaN/Inf or GL errors.
    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    render_target_begin(rt, rgba_black());
    {
        render_layer l = render_layer_push(1);
        const struct render_layer_buf *buf = &render_active_pass()->buf[l];

        // Huge origin (+1e308, -1e308) with on-screen dst: shifting dst by 8 px shifts
        // origin_rel by 8 px mod 16 instead of losing center.x to double ULP cancellation.
        render_grid(l, make_rect(0, 0, 128, 128), (struct render_grid_opts) {
            .color = rgba_white(), .origin = make_pt(1e308, -1e308), .step = 16.0, .width = 2.0f,
        });
        render_grid(l, make_rect(8, 8, 128, 128), (struct render_grid_opts) {
            .color = rgba_white(), .origin = make_pt(1e308, -1e308), .step = 16.0, .width = 2.0f,
        });
        require(expect_eq(buf->quads.len, 2U));
        expect(f64_all_finite(buf->quads.v[0].aux0[0], buf->quads.v[0].aux0[1]));
        expect(f64_all_finite(buf->quads.v[1].aux0[0], buf->quads.v[1].aux0[1]));
        expect_near(fabs((double) buf->quads.v[0].aux0[0] - (double) buf->quads.v[1].aux0[0]), 8.0, 1e-3);
        expect_near(fabs((double) buf->quads.v[0].aux0[1] - (double) buf->quads.v[1].aux0[1]), 8.0, 1e-3);

        // Huge opposing area/origin that overflow orig - center and float32 rect must emit 0 quads.
        render_grid(l, make_rect(0, 0, 128, 128), (struct render_grid_opts) {
            .color = rgba_white(),
            .origin = make_pt(2e306, -2e306),
            .step = 16.0,
            .width = 2.0f,
            .area = make_render_proj(1e306, -1e306, 1.0, 1.0),
        });
        expect_eq(buf->quads.len, 2U);

        // Overflowing 2*period dash falls back cleanly to solid (dash_len == 0).
        render_line(l, (struct line) { make_pos(16, 64), make_pos(112, 64) }, (struct render_line_opts) {
            .a_fg = rgba_white(), .width = 4.0f,
            .dash = { .len = FLT_MAX * 0.6f, .gap = FLT_MAX * 0.3f },
        });
        require(expect_eq(buf->quads.len, 3U));
        expect_eq(buf->quads.v[2].aux0[2], 0.0f);
        expect_eq(buf->quads.v[2].aux0[3], 0.0f);

        render_layer_pop();
    }
    render_target_end();
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    // 3. Dashed cap_round & cap_square lines with half_w > dash_gap:
    //    must produce zero stray dash fragments in the cap overhang regions beyond [A, B].
    render_target_begin(rt, rgba_black());
    {
        render_layer l = render_layer_push(1);
        render_line(l, (struct line) { make_pos(32, 32), make_pos(96, 32) }, (struct render_line_opts) {
            .a_fg = rgba_white(), .width = 24.0f, .cap = render_cap_round,
            .dash = { .len = 6.0f, .gap = 4.0f, .phase = 0.0f },
        });
        render_line(l, (struct line) { make_pos(32, 88), make_pos(96, 88) }, (struct render_line_opts) {
            .a_fg = rgba_white(), .width = 24.0f, .cap = render_cap_square,
            .dash = { .len = 6.0f, .gap = 4.0f, .phase = 0.0f },
        });
        render_layer_pop();
    }
    render_target_end();

    locus_cleanup(image_free) struct image cap_img = render_target_read(rt);
    require(!image_is_nil(cap_img));
    // Inside [32, 96]: dashes and gaps alternate cleanly on both lines.
    engine_check_px(test_loc_here(), &cap_img, 35, 32, rgba_white(), 1);
    engine_check_px(test_loc_here(), &cap_img, 40, 32, rgba_black(), 1);
    engine_check_px(test_loc_here(), &cap_img, 45, 32, rgba_white(), 1);
    engine_check_px(test_loc_here(), &cap_img, 35, 88, rgba_white(), 1);
    engine_check_px(test_loc_here(), &cap_img, 40, 88, rgba_black(), 1);
    engine_check_px(test_loc_here(), &cap_img, 45, 88, rgba_white(), 1);

    // In cap overhang regions [20..30] (before A=32) and [98..108] (after B=96):
    // every pixel must stay pitch black (zero periodic wrap-around dash fragments).
    for (uint32_t x = 20; x <= 30; ++x) {
        engine_check_px(test_loc_here(), &cap_img, x, 32, rgba_black(), 1);
        engine_check_px(test_loc_here(), &cap_img, x, 88, rgba_black(), 1);
    }
    for (uint32_t x = 98; x <= 108; ++x) {
        engine_check_px(test_loc_here(), &cap_img, x, 32, rgba_black(), 1);
        engine_check_px(test_loc_here(), &cap_img, x, 88, rgba_black(), 1);
    }

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_masked_staging(void)
{
    engine_test_begin();

    render_layer l = render_layer_push(1);
    struct render_layer_buf *buf = &render_active_pass()->buf[l];

    const struct render_masked_opts base_opts = {
        .mask_tex = 100U,
        .mask_rect = make_rect(1, 1, 64, 64),
        .uv_center = make_pt(0.5, 0.5),
        .uv_half_dx = make_pt(0.5, 0.0),
        .uv_half_dy = make_pt(0.0, 0.5),
        .tint = make_rgba(200, 150, 100, 255),
    };

    // Invalid / degenerate arguments emit nothing.
    struct render_masked_opts bad = base_opts;
    bad.mask_tex = 0;
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    render_masked(l, 10U, make_rect(0, 0, 0, 10), base_opts);
    render_masked(l, 10U, make_rect(0, 0, 10, -1), base_opts);
    bad = base_opts;
    bad.mask_rect = make_rect(1, 1, 0, 64);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    bad = base_opts;
    bad.mask_rect = make_rect(-1, 1, 64, 64);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    bad = base_opts;
    bad.mask_rect = make_rect((unit) UINT16_MAX + 1, 1, 64, 64);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    bad = base_opts;
    bad.mask_rect = make_rect(1, (unit) UINT16_MAX + 1, 64, 64);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    bad = base_opts;
    bad.uv_center = make_pt(NAN, 0.5);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    bad = base_opts;
    bad.uv_center = make_pt(2e38, 0.0);
    bad.uv_half_dx = make_pt(2e38, 0.0);
    render_masked(l, 10U, make_rect(0, 0, 10, 10), bad);
    render_check_layer_empty(test_loc_here(), l);

    // Two chunks sharing (floor_tex=10, mask_tex=100) coalesce into 1 draw call,
    // including negative world-space dst coordinates with world projection.
    const struct render_proj world = make_render_proj(-10.0, -10.0, 20.0, 20.0);
    struct render_masked_opts o0 = base_opts;
    o0.area = world;
    render_masked(l, 10U, make_rect(-4, -2, 2, 2), o0);
    render_masked(l, 10U, make_rect(-2, -2, 2, 2), o0);

    // Different mask_tex splits into a new draw call even with the same floor_tex.
    struct render_masked_opts o1 = o0;
    o1.mask_tex = 200U;
    o1.tint = rgba_nil();
    o1.alpha_mask = true;
    render_masked(l, 10U, make_rect(0, 0, 2, 2), o1);

    // Untextured masked quad (tex=0) also splits and sets has_tex=0.
    struct render_masked_opts o2 = o1;
    o2.alpha_mask = false;
    render_masked(l, 0U, make_rect(2, 0, 2, 2), o2);

    require(expect_eq(buf->quads.len, 4U));
    require(expect_eq(buf->cmds.len, 3U));

    render_check_cmd(test_loc_here(), &buf->cmds.v[0], render_cmd_quad_masked, 0, 2, false, rect_nil());
    expect_eq(buf->cmds.v[0].texture, 10U);
    expect_eq(buf->cmds.v[0].texture2, 100U);

    render_check_cmd(test_loc_here(), &buf->cmds.v[1], render_cmd_quad_masked, 2, 1, false, rect_nil());
    expect_eq(buf->cmds.v[1].texture, 10U);
    expect_eq(buf->cmds.v[1].texture2, 200U);

    render_check_cmd(test_loc_here(), &buf->cmds.v[2], render_cmd_quad_masked, 3, 1, false, rect_nil());
    expect_eq(buf->cmds.v[2].texture, 0U);
    expect_eq(buf->cmds.v[2].texture2, 200U);

    // Verify quad 0 world-space projection: [-4,-2] + [2,2] in [-10..10] -> [0.3..0.4, 0.4..0.5] of 1280x800.
    const struct gpu_quad *q0 = &buf->quads.v[0];
    expect_near(q0->rect[0], 0.35 * 1280.0, 1e-2);
    expect_near(q0->rect[1], 0.45 * 800.0, 1e-2);
    expect_near(q0->rect[2], 0.05 * 1280.0, 1e-2);
    expect_near(q0->rect[3], 0.05 * 800.0, 1e-2);
    expect_eq(q0->meta[0], rgba_pack(base_opts.tint));
    expect_eq(q0->meta[1], 1U | (1U << 16));
    expect_eq(q0->meta[2], (uint32_t) render_quad_masked);
    expect_eq(q0->meta[3], 1U); // has_tex=1, alpha_mask=0

    // Quad 2: default white tint + has_tex=1 + alpha_mask=1 -> flags=3.
    expect_eq(buf->quads.v[2].meta[0], rgba_pack(rgba_white()));
    expect_eq(buf->quads.v[2].meta[3], 3U);

    // Quad 3: untextured -> flags=0.
    expect_eq(buf->quads.v[3].meta[3], 0U);

    render_layer_pop();
    render_clear();
    engine_test_end();
}

static struct rgba render_masked_expected(
        struct rgba bg, struct rgba tex_col, struct rgba tint, uint8_t mask, bool alpha_mask)
{
    float bg_lin[4] = {0}, tex_lin[4] = {0}, tint_lin[4] = {0};
    rgba_to_linear_premul(bg, bg_lin);
    rgba_to_linear_premul(tex_col, tex_lin);
    rgba_to_linear_premul(tint, tint_lin);

    float m = (float) mask / 255.0f;
    float src_lin[4] = {0};
    for (size_t i = 0; i < array_len(src_lin); ++i)
        src_lin[i] = alpha_mask ? (tint_lin[i] * tex_lin[3]) : (tex_lin[i] * tint_lin[i]);

    float a_src = src_lin[3] * m;
    float out[4] = {
        src_lin[0] * m + bg_lin[0] * (1.0f - a_src),
        src_lin[1] * m + bg_lin[1] * (1.0f - a_src),
        src_lin[2] * m + bg_lin[2] * (1.0f - a_src),
        a_src + bg_lin[3] * (1.0f - a_src),
    };
    return rgba_unpremul_srgb(out);
}

static void t_render_masked_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    // Atlas-style 66x66 GL_R8 mask with 1 px zero gutter and 64x64 inner mask:
    //   x in [0..19]  -> m = 0   (masked-out)
    //   x in [20..43] -> m = 128 (mid-alpha)
    //   x in [44..63] -> m = 255 (masked-in)
    uint32_t mask_tex = render_tex_r8_alloc(66, 66);
    require(expect_ne(mask_tex, 0U));
    uint8_t mask_px[64 * 64] = {0};
    for (uint32_t y = 0; y < 64; ++y) {
        for (uint32_t x = 0; x < 64; ++x) {
            uint8_t m = 0;
            if (x >= 44) m = 255;
            else if (x >= 20) m = 128;
            mask_px[y * 64 + x] = m;
        }
    }
    render_tex_r8_update(mask_tex, 1, 1, 64, 64, mask_px);

    // Repeating 2x2 floor texture:
    //   (0,0)=red, (1,0)=green, (0,1)=blue, (1,1)=yellow
    const struct rgba floor_tl = make_rgba(255, 40, 40, 255);
    const struct rgba floor_tr = make_rgba(40, 255, 40, 255);
    const struct rgba floor_bl = make_rgba(40, 40, 255, 255);
    const struct rgba floor_br = make_rgba(255, 255, 40, 255);
    locus_cleanup(image_free) struct image floor_img = image_new(2, 2);
    require(!image_is_nil(floor_img));
    *image_at(&floor_img, 0, 0) = floor_tl;
    *image_at(&floor_img, 1, 0) = floor_tr;
    *image_at(&floor_img, 0, 1) = floor_bl;
    *image_at(&floor_img, 1, 1) = floor_br;
    uint32_t floor_tex = render_tex_alloc(&floor_img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_repeat,
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(floor_tex, 0U));

    // Alpha-mask test sprite: top half opaque bright green, bottom half transparent green.
    locus_cleanup(image_free) struct image wash_img = image_new(2, 2);
    require(!image_is_nil(wash_img));
    *image_at(&wash_img, 0, 0) = make_rgba(0, 255, 0, 255);
    *image_at(&wash_img, 1, 0) = make_rgba(0, 255, 0, 255);
    *image_at(&wash_img, 0, 1) = make_rgba(0, 255, 0, 0);
    *image_at(&wash_img, 1, 1) = make_rgba(0, 255, 0, 0);
    uint32_t wash_tex = render_tex_alloc(&wash_img, (struct render_tex_alloc_opts) {
        .filter = render_filter_nearest,
        .no_mipmaps = true,
    });
    require(expect_ne(wash_tex, 0U));

    // Mipmapped linear checkerboard floor texture so mip 2 (average of c0/c1)
    // differs sharply from mip 0 texels, verifying uniform derivative hoisting
    // across discard edges.
    const struct rgba mip_c0 = make_rgba(20, 40, 220, 255);
    const struct rgba mip_c1 = make_rgba(220, 200, 40, 255);
    float mip_l0[4] = {0}, mip_l1[4] = {0};
    rgba_to_linear_premul(mip_c0, mip_l0);
    rgba_to_linear_premul(mip_c1, mip_l1);
    const struct rgba mip_avg = make_rgba(
            linear_to_srgb_u8(0.5f * (mip_l0[0] + mip_l1[0])),
            linear_to_srgb_u8(0.5f * (mip_l0[1] + mip_l1[1])),
            linear_to_srgb_u8(0.5f * (mip_l0[2] + mip_l1[2])),
            255);
    locus_cleanup(image_free) struct image mip_img = image_new(4, 4);
    require(!image_is_nil(mip_img));
    for (uint32_t y = 0; y < 4; ++y) {
        for (uint32_t x = 0; x < 4; ++x)
            *image_at(&mip_img, x, y) = ((x ^ y) & 1U) ? mip_c1 : mip_c0;
    }
    uint32_t mip_tex = render_tex_alloc(&mip_img, (struct render_tex_alloc_opts) {
        .wrap_x = render_wrap_repeat,
        .wrap_y = render_wrap_repeat,
        .filter = render_filter_linear,
        .no_mipmaps = false,
    });
    require(expect_ne(mip_tex, 0U));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct rgba bg = make_rgba(20, 40, 60, 255);
    const struct rgba tint_a = make_rgba(220, 80, 40, 255);
    const struct rgba tint_b = make_rgba(200, 150, 255, 255);
    const struct rgba tint_c = make_rgba(255, 60, 180, 255);
    const struct rect mask_rect = make_rect(1, 1, 64, 64);

    render_target_begin(rt, bg);
    render_layer l = render_layer_push(1);

    // (a) Top-left [0..64, 0..64]: solid untextured tint (tex = 0).
    render_masked(l, 0U, make_rect(0, 0, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .tint = tint_a,
    });

    // (b) Top-right [64..128, 0..64]: repeating floor texture with +90 deg rotated affine UVs.
    //   uv = (1, 1) + corner.x * (0, 1) + corner.y * (-1, 0):
    //   u = 1 - corner.y (cols 0/1 swap along Y), v = 1 + corner.x (rows 0/1 advance along X).
    render_masked(l, floor_tex, make_rect(64, 0, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .uv_center = make_pt(1.0, 1.0),
        .uv_half_dx = make_pt(0.0, 1.0),
        .uv_half_dy = make_pt(-1.0, 0.0),
        .tint = tint_b,
    });

    // (c) Bottom-left [0..64, 64..128]: alpha_mask = true wash renders tint * mask ignoring floor RGB.
    render_masked(l, wash_tex, make_rect(0, 64, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .uv_center = make_pt(0.5, 0.5),
        .uv_half_dx = make_pt(0.5, 0.0),
        .uv_half_dy = make_pt(0.0, 0.5),
        .tint = tint_c,
        .alpha_mask = true,
    });

    // (d) Bottom-right [64..128, 64..128]: mipmapped linear floor across discard boundary.
    render_masked(l, mip_tex, make_rect(64, 64, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .uv_center = make_pt(0.5, 0.5),
        .uv_half_dx = make_pt(16.0, 0.0),
        .uv_half_dy = make_pt(0.0, 16.0),
        .tint = rgba_white(),
    });

    render_layer_pop();
    render_target_end();
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    require(!image_is_nil(out));

    // (a) Untextured tint: m=0 -> bg, m=128 -> half blend, m=255 -> tint_a.
    engine_check_px(test_loc_here(), &out, 10, 32, bg, 1);
    engine_check_px(test_loc_here(), &out, 32, 32,
            render_masked_expected(bg, rgba_white(), tint_a, 128, false), 2);
    engine_check_px(test_loc_here(), &out, 54, 32, tint_a, 1);

    // (b) Repeating floor + rotated UVs + tint_b:
    //   x=74 (local x=10, m=0) -> bg
    engine_check_px(test_loc_here(), &out, 74, 16, bg, 1);
    //   x=98 (local x=34, m=128 -> v=1.078 -> row 0), y=8 (u=1.734 -> col 1) -> floor_tr * tint_b
    engine_check_px(test_loc_here(), &out, 98, 8,
            render_masked_expected(bg, floor_tr, tint_b, 128, false), 2);
    //   at x=120 (local x=56, m=255, corner.x=+0.75 -> v=1.75 -> row 1):
    //     y=8  (u=1.73 -> col 1) -> floor_br * tint_b
    //     y=24 (u=1.23 -> col 0) -> floor_bl * tint_b
    engine_check_px(test_loc_here(), &out, 120, 8,
            render_masked_expected(bg, floor_br, tint_b, 255, false), 2);
    engine_check_px(test_loc_here(), &out, 120, 24,
            render_masked_expected(bg, floor_bl, tint_b, 255, false), 2);

    // (c) alpha_mask = true wash:
    //   Top half (y=80, wash alpha=255): m=0 -> bg, m=128 -> half tint_c, m=255 -> exact tint_c (ignoring green RGB!).
    engine_check_px(test_loc_here(), &out, 10, 80, bg, 1);
    engine_check_px(test_loc_here(), &out, 32, 80,
            render_masked_expected(bg, rgba_white(), tint_c, 128, true), 2);
    engine_check_px(test_loc_here(), &out, 54, 80, tint_c, 1);
    //   Bottom half (y=112, wash alpha=0): even m=255 leaves bg untouched.
    engine_check_px(test_loc_here(), &out, 54, 112, bg, 1);

    // (d) Mipmapped linear checkerboard across discard/painted edge:
    //   uv_half = (16, 16) over 64px => 0.5 cycles/px => 2 texels/px => mip 1/2 average,
    //   NOT raw mip-0 checkerboard texels.
    engine_check_px(test_loc_here(), &out, 74, 96, bg, 1);
    engine_check_px(test_loc_here(), &out, 84, 96,
            render_masked_expected(bg, mip_avg, rgba_white(), 128, false), 4);
    engine_check_px(test_loc_here(), &out, 96, 96,
            render_masked_expected(bg, mip_avg, rgba_white(), 128, false), 4);
    engine_check_px(test_loc_here(), &out, 108, 96, mip_avg, 4);
    engine_check_px(test_loc_here(), &out, 118, 96, mip_avg, 4);

    // (e) Semi-transparent tint (a < 255) and render_blend_copy discard preservation:
    //   m == 0 discards instead of overwriting bg with 0; m == 255 writes tint_semi.
    const struct rgba tint_semi = make_rgba(200, 100, 60, 128);
    render_target_begin(rt, bg);
    l = render_layer_push(1);
    render_masked(l, 0U, make_rect(0, 0, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .tint = tint_semi,
    });
    render_masked(l, 0U, make_rect(64, 0, 64, 64), (struct render_masked_opts) {
        .mask_tex = mask_tex,
        .mask_rect = mask_rect,
        .tint = tint_a,
        .blend = render_blend_copy,
    });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image out2 = render_target_read(rt);
    require(!image_is_nil(out2));
    engine_check_px(test_loc_here(), &out2, 10, 32, bg, 1);
    engine_check_px(test_loc_here(), &out2, 54, 32,
            render_masked_expected(bg, rgba_white(), tint_semi, 255, false), 2);
    engine_check_px(test_loc_here(), &out2, 74, 32, bg, 1);
    engine_check_px(test_loc_here(), &out2, 118, 32, tint_a, 1);

    render_target_free(rt);
    render_tex_free(mip_tex);
    render_tex_free(wash_tex);
    render_tex_free(floor_tex);
    render_tex_free(mask_tex);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_stream_buf_ring_and_vram(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64), .no_msaa = true,
    })));

    uint64_t vram0 = engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers];
    struct render_stream_buf sb = {0};
    glCreateBuffers(1, &sb.id);
    require(expect_ne(sb.id, 0U));

    // 1. Initial reserve allocates 4096B capacity and tracks VRAM delta.
    size_t off0 = render_stream_reserve(&sb, 100U, 16U);
    expect_eq(off0, 0U);
    expect_eq(sb.cap, 4096U);
    expect_eq(sb.head, 100U);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0 + 4096U);

    // 2. Subsequent reserve fitting inside cap sub-allocates aligned without orphaning/growing.
    size_t off1 = render_stream_reserve(&sb, 200U, 64U);
    expect_eq(off1, 128U);
    expect_eq(sb.cap, 4096U);
    expect_eq(sb.head, 328U);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0 + 4096U);

    size_t off2 = render_stream_reserve(&sb, 3700U, 64U);
    expect_eq(off2, 384U);
    expect_eq(sb.head, 4084U);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0 + 4096U);

    // 3. Overflowing remaining space wraps head to 0 without resizing cap or changing VRAM.
    size_t off_wrap = render_stream_reserve(&sb, 64U, 16U);
    expect_eq(off_wrap, 0U);
    expect_eq(sb.cap, 4096U);
    expect_eq(sb.head, 64U);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0 + 4096U);

    // 4. Oversize allocation doubles cap and adds exact VRAM delta.
    size_t off_grow = render_stream_reserve(&sb, 5000U, 16U);
    expect_eq(off_grow, 0U);
    expect_eq(sb.cap, 8192U);
    expect_eq(sb.head, 5000U);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0 + 8192U);

    glDeleteBuffers(1, &sb.id);
    perf_vram_sub(engine_vram_gpu_buffers, sb.cap);
    expect_eq(engine_vram_snapshot(false).bytes[engine_vram_gpu_buffers], vram0);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_render_near_flt_max_ndc_guards(void)
{
    engine_test_begin();

    render_layer l = render_layer_push(1);
    struct render_layer_buf *buf = &render_active_pass()->buf[l];

    // 1. render_rect producing finite center/half near FLT_MAX whose NDC overflows.
    render_rect(l, make_rect(0, 0, 20000000000LL, 20000000000LL), (struct render_rect_opts) {
        .fill = rgba_white(),
        .area = make_render_proj(0.0, 0.0, 1e-25, 1e-25),
    });
    render_check_layer_empty(test_loc_here(), l);

    // 2. render_push_quad_ex rejects near-FLT_MAX X, Y, and combined extents.
    struct gpu_quad q_bad_x = {
        .rect = { 0.6f * FLT_MAX, 0.0f, 1.0f, 1.0f },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { rgba_pack(rgba_white()), 0U, render_quad_rect, 0U },
    };
    struct gpu_quad q_bad_y = {
        .rect = { 0.0f, -0.6f * FLT_MAX, 1.0f, 1.0f },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { rgba_pack(rgba_white()), 0U, render_quad_rect, 0U },
    };
    struct gpu_quad q_bad_ext = {
        .rect = { 0.0f, 0.0f, 0.3f * FLT_MAX, 0.3f * FLT_MAX },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { rgba_pack(rgba_white()), 0U, render_quad_rect, 0U },
    };
    render_push_quad_ex(l, render_cmd_quad_prim, render_blend_over, 0U, 0U, &q_bad_x);
    render_push_quad_ex(l, render_cmd_quad_prim, render_blend_over, 0U, 0U, &q_bad_y);
    render_push_quad_ex(l, render_cmd_quad_prim, render_blend_over, 0U, 0U, &q_bad_ext);
    render_check_layer_empty(test_loc_here(), l);

    // 3. render_cmd_quad_tex / render_cmd_quad_font reject aux0 UV span overflow.
    struct gpu_quad q_bad_u = {
        .rect = { 10.0f, 10.0f, 5.0f, 5.0f },
        .aux0 = { -0.75f * FLT_MAX, 0.0f, 0.75f * FLT_MAX, 1.0f },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { rgba_pack(rgba_white()), 0U, render_quad_tex, 0U },
    };
    struct gpu_quad q_bad_v = {
        .rect = { 10.0f, 10.0f, 5.0f, 5.0f },
        .aux0 = { 0.0f, -0.75f * FLT_MAX, 1.0f, 0.75f * FLT_MAX },
        .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
        .meta = { rgba_pack(rgba_white()), 0U, render_quad_tex, 0U },
    };
    render_push_quad_ex(l, render_cmd_quad_tex, render_blend_over, 1U, 0U, &q_bad_u);
    render_push_quad_ex(l, render_cmd_quad_font, render_blend_over, 1U, 0U, &q_bad_v);
    render_check_layer_empty(test_loc_here(), l);

    // 4. render_push_light_composite drops overflowing tile quads while keeping valid ones.
    struct gpu_quad hdr_ok = {
        .rect = { 0.0f, 0.0f, 1.0f / 128.0f, 1.0f / 128.0f },
        .aux1 = { 1.0f, 0.0f, 1.0f, 1.0f },
    };
    render_push_light_composite(l, 1U, 2U, 3U, &hdr_ok, &q_bad_x, 1U);
    render_check_layer_empty(test_loc_here(), l);

    struct gpu_quad lc_tiles[2] = {
        q_bad_x,
        {
            .rect = { 64.0f, 64.0f, 64.0f, 64.0f },
            .aux0 = { 0.0f, 1.0f, 1.0f, 0.0f },
            .aux1 = { 1.0f, 0.0f, 0.0f, 0.0f },
            .meta = { 0U, 0U, render_quad_tex, 0U },
        },
    };
    render_push_light_composite(l, 1U, 2U, 3U, &hdr_ok, lc_tiles, 2U);
    expect_eq(buf->quads.len, 2U); // hdr_ok + 1 valid tile
    expect_eq(buf->cmds.len, 1U);
    expect_eq(buf->cmds.v[0].count, 1U);

    // 5. render_mesh rejects vertices whose 2 * |p| + 1 overflows float32.
    struct mesh m = {0};
    struct mesh_vert bad_x_verts[3] = {
        { .x = 0.6 * (double) FLT_MAX, .y = 0.0, .color = rgba_white() },
        { .x = 10.0, .y = 0.0, .color = rgba_white() },
        { .x = 0.0, .y = 10.0, .color = rgba_white() },
    };
    uint32_t elems[3] = { 0, 1, 2 };
    arr_append(&m.verts, bad_x_verts, 3);
    arr_append(&m.elems, elems, 3);
    render_mesh(l, &m, (struct render_mesh_opts) {
        .color = rgba_white(),
        .area = make_render_proj(0.0, 0.0, 1280.0, 800.0),
    });
    expect_eq(buf->verts.len, 0U);
    expect_eq(buf->elems.len, 0U);

    m.verts.v[0].x = 0.0;
    m.verts.v[0].y = -0.6 * (double) FLT_MAX;
    render_mesh(l, &m, (struct render_mesh_opts) {
        .color = rgba_white(),
        .area = make_render_proj(0.0, 0.0, 1280.0, 800.0),
    });
    expect_eq(buf->verts.len, 0U);
    expect_eq(buf->elems.len, 0U);

    m.verts.v[0].y = 0.0;
    render_mesh(l, &m, (struct render_mesh_opts) {
        .color = rgba_white(),
        .area = make_render_proj(0.0, 0.0, 1280.0, 800.0),
    });
    expect_eq(buf->verts.len, 3U);
    expect_eq(buf->elems.len, 3U);

    mesh_free(&m);
    render_layer_pop();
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
    test_case(render_circle_cone_and_dash_gl),
    test_case(render_checker_dashed_rect_and_grid_gl),
    test_case(render_mesh_textured_and_edge_aa_gl),
    test_case(render_blend_modes_gl),
    test_case(render_nested_hdr_targets_gl),
    test_case(render_prim_options_gl),
    test_case(render_prim_ellipses_and_geom_meshes),
    test_case(render_ellipse_gl),
    test_case(render_poly_and_path_gl),
    test_case(render_alpha_mask_and_mesh_mod_gl),
    test_case(render_target_non_gl_stub),
    test_case(render_dash_and_grid_regressions_gl),
    test_case(render_masked_staging),
    test_case(render_masked_gl),
    test_case(render_stream_buf_ring_and_vram),
    test_case(render_near_flt_max_ndc_guards),
    test_fuzz_case(render_fuzz),
};
