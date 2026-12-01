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
    expect_eq(render_test_clip(&got), exp_active);
    expect_eq(render_test_clip_depth(), exp_depth);
    if (exp_active) {
        expect_eq(got.x, exp_clip.x);
        expect_eq(got.y, exp_clip.y);
        expect_eq(got.w, exp_clip.w);
        expect_eq(got.h, exp_clip.h);
    }
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void render_layer_stack(void)
{
    engine_test_begin();

    expect_eq(render_test_layer_top(), 0);
    expect_eq(render_test_layer_depth(), 0);

    render_layer l0 = render_layer_push(3);
    expect_eq(l0, 0);
    expect_eq(render_test_layer_top(), 3);
    expect_eq(render_test_layer_depth(), 1);

    render_layer l1 = render_layer_push(2);
    expect_eq(l1, 3);
    expect_eq(render_test_layer_top(), 5);
    expect_eq(render_test_layer_depth(), 2);

    render_layer_pop();
    expect_eq(render_test_layer_top(), 3);
    expect_eq(render_test_layer_depth(), 1);

    // max is still 5 while top is 3: push_max returns 5 and sets top to 6.
    render_layer ov = render_layer_push_max();
    expect_eq(ov, 5);
    expect_eq(render_test_layer_top(), 6);
    expect_eq(render_test_layer_depth(), 2);

    render_layer_pop();
    render_layer_pop();
    expect_eq(render_test_layer_top(), 0);
    expect_eq(render_test_layer_depth(), 0);

    // render_clear() resets max as well as top/depth.
    (void) render_layer_push(4);
    render_clear();
    expect_eq(render_test_layer_top(), 0);
    expect_eq(render_test_layer_depth(), 0);
    expect_eq(render_layer_push_max(), 0);
    expect_eq(render_test_layer_top(), 1);
    render_layer_pop();

    engine_test_end();
}

static void render_clip_stack_and_intersection(void)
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
    expect(render_test_clip(&disjoint));
    expect_eq(render_test_clip_depth(), 3);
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

static void render_primitives_and_clear(void)
{
    engine_test_begin();

    render_layer base = render_layer_push(4);
    const struct rgba red = make_rgba(255, 0, 0, 255);
    const struct rgba blue = make_rgba(0, 0, 255, 255);

    render_line(base, red, (struct line) { make_pos(0, 0), make_pos(100, 50) });
    render_line_gradient(base, red, make_pos(10, 10), blue, make_pos(20, 20));
    expect_eq(render_test_vtx_len(base, render_type_prim_line), 4);
    expect_eq(render_test_idx_len(base, render_type_prim_line), 4);

    float fg0[4] = {0}, fg1[4] = {0};
    expect(render_test_prim_vtx(base, render_type_prim_line, 2, nullptr, fg0));
    expect(render_test_prim_vtx(base, render_type_prim_line, 3, nullptr, fg1));
    expect_near(fg0[0], 1.0, 1e-4);
    expect_near(fg0[2], 0.0, 1e-4);
    expect_near(fg1[0], 0.0, 1e-4);
    expect_near(fg1[2], 1.0, 1e-4);

    render_rect_line(base + 1, red, make_rect(10, 20, 30, 40));
    expect_eq(render_test_vtx_len(base + 1, render_type_prim_line), 4);
    expect_eq(render_test_idx_len(base + 1, render_type_prim_line), 8);

    render_triangle(base + 1, blue, (struct triangle) {
            make_pos(0, 0), make_pos(10, 0), make_pos(0, 10),
    });
    expect_eq(render_test_vtx_len(base + 1, render_type_prim_tri), 3);
    expect_eq(render_test_idx_len(base + 1, render_type_prim_tri), 3);

    render_circle_line(base + 2, red, make_pos(200, 200), 40, 3);
    expect_eq(render_test_vtx_len(base + 2, render_type_prim_line), 12);
    expect_eq(render_test_idx_len(base + 2, render_type_prim_line), 24);

    render_circle_fill(base + 2, red, blue, make_pos(200, 200), 40, 3);
    expect_eq(render_test_vtx_len(base + 2, render_type_prim_tri), 13);
    expect_eq(render_test_idx_len(base + 2, render_type_prim_tri), 36);

    render_rect_fill(base + 3, red, make_rect(10, 10, 50, 20));
    expect_eq(render_test_vtx_len(base + 3, render_type_prim_tri), 4);
    expect_eq(render_test_idx_len(base + 3, render_type_prim_tri), 6);

    render_layer_pop();
    render_draw();

    render_clear();
    expect_eq(render_test_vtx_len(0, render_type_prim_line), 0);
    expect_eq(render_test_idx_len(0, render_type_prim_line), 0);
    expect_eq(render_test_vtx_len(1, render_type_prim_tri), 0);
    expect_eq(render_test_vtx_len(2, render_type_prim_tri), 0);
    expect_eq(render_test_vtx_len(3, render_type_prim_tri), 0);

    engine_test_end();
}

static void render_rect_fill_clipping(void)
{
    engine_test_begin();

    const struct rect area = make_rect(0, 0, 200, 100);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_layer l = render_layer_push(2);

    // Zero or negative dimensions emit nothing.
    render_rect_fill_a(l, white, make_rect(10, 10, 0, 20), area);
    render_rect_fill_a(l, white, make_rect(10, 10, 20, -5), area);
    expect_eq(render_test_vtx_len(l, render_type_prim_tri), 0);

    // Fully clipped out emits 0 vertices.
    render_clip_push(make_rect(50, 20, 40, 30));
    render_rect_fill_a(l, white, make_rect(0, 0, 40, 20), area);
    render_rect_fill_a(l, white, make_rect(90, 20, 20, 30), area);
    expect_eq(render_test_vtx_len(l, render_type_prim_tri), 0);

    // Partially clipped emits 4 vertices with NDC matching [60..90] x [25..50].
    render_rect_fill_a(l + 1, white, make_rect(60, 25, 60, 50), area);
    expect_eq(render_test_vtx_len(l + 1, render_type_prim_tri), 4);
    expect_eq(render_test_idx_len(l + 1, render_type_prim_tri), 6);

    float p0[4] = {0}, p3[4] = {0};
    expect(render_test_prim_vtx(l + 1, render_type_prim_tri, 0, p0, nullptr));
    expect(render_test_prim_vtx(l + 1, render_type_prim_tri, 3, p3, nullptr));
    expect_near(p0[0], render_check_ndc_x(60, area), 1e-4);
    expect_near(p0[1], render_check_ndc_y(25, area), 1e-4);
    expect_near(p3[0], render_check_ndc_x(90, area), 1e-4);
    expect_near(p3[1], render_check_ndc_y(50, area), 1e-4);

    render_clip_pop();
    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void render_text_modes_and_clipping(void)
{
    engine_test_begin();

    const struct rgba fg = make_rgba(255, 255, 255, 255);
    const struct rgba halo = make_rgba(255, 0, 0, 255);
    const struct rect area = engine_area();

    // Synthetic mode: empty and whitespace-only strings emit 0 vertices.
    render_layer l = render_layer_push(4);
    const struct font_spec f_raster = make_font(font_face_mono, 16);
    render_text(l, f_raster, fg, make_pos(10, 10), str_nil());
    render_text(l, f_raster, fg, make_pos(10, 10), str_lit("  \n "));
    expect_eq(render_test_vtx_len(l, render_type_font), 0);

    // "a b\nc" -> 3 visible glyphs = 12 vertices, 18 indices.
    render_text(l, f_raster, fg, make_pos(10, 10), str_lit("a b\nc"));
    expect_eq(render_test_vtx_len(l, render_type_font), 12);
    expect_eq(render_test_idx_len(l, render_type_font), 18);

    float first_pos[4] = {0}, third_pos[4] = {0};
    expect(render_test_font_vtx(l, 0, first_pos, nullptr, nullptr, nullptr, nullptr));
    expect(render_test_font_vtx(l, 8, third_pos, nullptr, nullptr, nullptr, nullptr));
    expect_lt(third_pos[1], first_pos[1]);

    // Switch to real FreeType glyphs for UV clipping and SDF halo checks.
    font_test_clear_overrides();

    render_text_a(l + 1, f_raster, fg, make_pos(100, 100), area, str_lit("M"));
    require(expect_eq(render_test_vtx_len(l + 1, render_type_font), 4));

    float uv_full0[2] = {0}, uv_full1[2] = {0}, sdf_r[2] = {0};
    expect(render_test_font_vtx(l + 1, 0, nullptr, uv_full0, nullptr, nullptr, sdf_r));
    expect(render_test_font_vtx(l + 1, 3, nullptr, uv_full1, nullptr, nullptr, nullptr));
    expect_near(sdf_r[0], 0.0, 1e-4);
    expect_near(sdf_r[1], 0.0, 1e-4);
    expect_lt(uv_full0[0], uv_full1[0]);
    expect_lt(uv_full0[1], uv_full1[1]);

    // Completely clipped out emits 0 vertices.
    render_clip_push(make_rect(0, 0, 50, 50));
    render_text_a(l + 2, f_raster, fg, make_pos(100, 100), area, str_lit("M"));
    expect_eq(render_test_vtx_len(l + 2, render_type_font), 0);
    render_clip_pop();

    // Partially clipped horizontally crops UVs proportionally inside [u0, u1].
    struct font_metrics fm = font_metrics(f_raster);
    unit half_w = locus_max((unit) 1, fm.mono_w / 2);
    render_clip_push(make_rect(100, 100, half_w, fm.line_h + 16));
    render_text_a(l + 2, f_raster, fg, make_pos(100, 100), area, str_lit("M"));
    require(expect_eq(render_test_vtx_len(l + 2, render_type_font), 4));
    float uv_clip0[2] = {0}, uv_clip1[2] = {0};
    expect(render_test_font_vtx(l + 2, 0, nullptr, uv_clip0, nullptr, nullptr, nullptr));
    expect(render_test_font_vtx(l + 2, 3, nullptr, uv_clip1, nullptr, nullptr, nullptr));
    expect_ge(uv_clip0[0], uv_full0[0]);
    expect_lt(uv_clip1[0], uv_full1[0]);
    render_clip_pop();

    // SDF halo mode emits sdf = {1.0, halo_dist > 0} and halo RGBA.
    const struct font_spec f_sdf = make_font_sdf(font_face_mono, 32);
    render_text_halo_a(
            l + 3, f_sdf, fg, halo, 4.0f, make_pos(200, 200), area, str_lit("A"));
    require(expect_eq(render_test_vtx_len(l + 3, render_type_font), 4));
    float sdf_s[2] = {0}, halo_v[4] = {0};
    expect(render_test_font_vtx(l + 3, 0, nullptr, nullptr, nullptr, halo_v, sdf_s));
    expect_near(sdf_s[0], 1.0, 1e-4);
    expect_gt(sdf_s[1], 0.0);
    expect_le(sdf_s[1], 0.4501);
    expect_near(halo_v[0], 1.0, 1e-4);
    expect_near(halo_v[1], 0.0, 1e-4);

    // SDF with halo_px <= 0 or rgba_nil() halo emits sdf = {1.0, 0.0}.
    render_text_halo_a(
            l + 3, f_sdf, fg, halo, 0.0f, make_pos(200, 200), area, str_lit("A"));
    render_text_halo_a(
            l + 3, f_sdf, fg, halo, -2.0f, make_pos(200, 200), area, str_lit("A"));
    render_text_halo_a(
            l + 3, f_sdf, fg, rgba_nil(), 4.0f, make_pos(200, 200), area, str_lit("A"));
    require(expect_eq(render_test_vtx_len(l + 3, render_type_font), 16));
    for (size_t q = 1; q <= 3; ++q) {
        float sdf_zero[2] = {0};
        expect(render_test_font_vtx(l + 3, q * 4, nullptr, nullptr, nullptr, nullptr, sdf_zero));
        expect_near(sdf_zero[0], 1.0, 1e-4);
        expect_near(sdf_zero[1], 0.0, 1e-4);
    }

    // Partially clipped vertically crops UVs proportionally inside [v0, v1].
    float pos_full0[4] = {0}, pos_full3[4] = {0};
    expect(render_test_font_vtx(l + 1, 0, pos_full0, nullptr, nullptr, nullptr, nullptr));
    expect(render_test_font_vtx(l + 1, 3, pos_full3, nullptr, nullptr, nullptr, nullptr));
    double gy0 = (double) area.y + ((1.0 - (double) pos_full0[1]) * 0.5) * (double) area.h;
    double gy1 = (double) area.y + ((1.0 - (double) pos_full3[1]) * 0.5) * (double) area.h;
    unit cy0 = (unit) llround(gy0 + 2.0);
    unit cy1 = (unit) llround(gy1 - 2.0);
    require(expect_lt(cy0, cy1));

    render_layer_pop();
    render_clear();
    l = render_layer_push(1);
    render_clip_push(make_rect(100, cy0, fm.mono_w + 16, cy1 - cy0));
    render_text_a(l, f_raster, fg, make_pos(100, 100), area, str_lit("M"));
    require(expect_eq(render_test_vtx_len(l, render_type_font), 4));

    float uv_vclip0[2] = {0}, uv_vclip1[2] = {0};
    expect(render_test_font_vtx(l, 0, nullptr, uv_vclip0, nullptr, nullptr, nullptr));
    expect(render_test_font_vtx(l, 3, nullptr, uv_vclip1, nullptr, nullptr, nullptr));
    double exp_v0 = (double) uv_full0[1]
        + (((double) cy0 - gy0) / (gy1 - gy0)) * (double) (uv_full1[1] - uv_full0[1]);
    double exp_v1 = (double) uv_full0[1]
        + (((double) cy1 - gy0) / (gy1 - gy0)) * (double) (uv_full1[1] - uv_full0[1]);
    expect_gt(uv_vclip0[1], uv_full0[1]);
    expect_lt(uv_vclip1[1], uv_full1[1]);
    expect_near(uv_vclip0[1], exp_v0, 1e-4);
    expect_near(uv_vclip1[1], exp_v1, 1e-4);
    render_clip_pop();

    render_layer_pop();
    render_clear();
    expect_eq(render_test_vtx_len(l, render_type_font), 0);

    engine_test_end();
}

static void render_large_coord_projection(void)
{
    engine_test_begin();

    const unit mid = (unit) 1 << 31;
    const struct rect area = make_rect(mid, mid, 1000, 1000);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_layer l = render_layer_push(2);

    render_rect_fill_a(l, white, make_rect(mid + 250, mid + 500, 250, 250), area);
    require(expect_eq(render_test_vtx_len(l, render_type_prim_tri), 4));

    float p0[4] = {0}, p3[4] = {0};
    expect(render_test_prim_vtx(l, render_type_prim_tri, 0, p0, nullptr));
    expect(render_test_prim_vtx(l, render_type_prim_tri, 3, p3, nullptr));
    expect_near(p0[0], render_check_ndc_x(mid + 250, area), 1e-5);
    expect_near(p0[1], render_check_ndc_y(mid + 500, area), 1e-5);
    expect_near(p3[0], render_check_ndc_x(mid + 500, area), 1e-5);
    expect_near(p3[1], render_check_ndc_y(mid + 750, area), 1e-5);

    render_line_a(
            l + 1, white,
            (struct line) { make_pos(mid + 100, mid + 200), make_pos(mid + 900, mid + 800) },
            area);
    require(expect_eq(render_test_vtx_len(l + 1, render_type_prim_line), 2));

    float la[4] = {0}, lb[4] = {0};
    expect(render_test_prim_vtx(l + 1, render_type_prim_line, 0, la, nullptr));
    expect(render_test_prim_vtx(l + 1, render_type_prim_line, 1, lb, nullptr));
    expect_near(la[0], render_check_ndc_x(mid + 100, area), 1e-5);
    expect_near(la[1], render_check_ndc_y(mid + 200, area), 1e-5);
    expect_near(lb[0], render_check_ndc_x(mid + 900, area), 1e-5);
    expect_near(lb[1], render_check_ndc_y(mid + 800, area), 1e-5);

    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void render_unbalanced_stack_diagnostics(void)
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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case render_tests[] = {
    test_case(render_layer_stack),
    test_case(render_clip_stack_and_intersection),
    test_case(render_primitives_and_clear),
    test_case(render_rect_fill_clipping),
    test_case(render_text_modes_and_clipping),
    test_case(render_large_coord_projection),
    test_case(render_unbalanced_stack_diagnostics),
};
