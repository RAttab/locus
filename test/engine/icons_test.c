/* icons_test.c
   Rémi Attab (remi.attab@gmail.com), 08 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void icons_check_bucket(
        struct test_loc loc,
        unit logical_px,
        struct engine_scale scale,
        uint16_t exp)
{
    test_scope_push(loc, "px=%ld scale=(%.2f,%.2f) exp=%u",
            (long) logical_px, (double) scale.x, (double) scale.y, exp);
    expect_eq(icon_bucket_for(logical_px, scale), exp);
    test_scope_pop();
}

static size_t icons_count_lit(
        const struct image *img,
        uint32_t x0,
        uint32_t y0,
        uint32_t w,
        uint32_t h,
        uint8_t min_ch)
{
    size_t count = 0;
    for (uint32_t y = y0; y < y0 + h; ++y) {
        for (uint32_t x = x0; x < x0 + w; ++x) {
            struct rgba c = *image_at((struct image *) img, x, y);
            if (c.r >= min_ch || c.g >= min_ch || c.b >= min_ch)
                ++count;
        }
    }
    return count;
}

static size_t icons_check_mono_tint(
        struct test_loc loc,
        const struct image *img,
        struct rect r,
        int ch,
        uint8_t min_ch)
{
    test_scope_push(loc, "rect=(%ld,%ld,%ld,%ld) ch=%d",
            (long) r.x, (long) r.y, (long) r.w, (long) r.h, ch);
    size_t lit = 0;
    for (uint32_t y = (uint32_t) r.y; y < (uint32_t) (r.y + r.h); ++y) {
        for (uint32_t x = (uint32_t) r.x; x < (uint32_t) (r.x + r.w); ++x) {
            struct rgba c = *image_at((struct image *) img, x, y);
            uint8_t vals[3] = { c.r, c.g, c.b };
            for (int k = 0; k < 3; ++k) {
                if (k == ch) {
                    if (vals[k] >= min_ch) ++lit;
                }
                else {
                    expect_le(vals[k], 2U);
                }
            }
        }
    }
    test_scope_pop();
    return lit;
}

static void icons_check_tile(
        struct test_loc loc,
        const struct image *atlas,
        struct str name,
        bool is_color,
        uint32_t x0,
        uint32_t y0,
        uint16_t px)
{
    test_scope_push(loc, "icon=%.*s px=%u pos=(%u,%u)",
            (int) name.len, name.str, px, x0, y0);

    bool in_bounds = x0 >= 1 && y0 >= 1 && x0 + px < atlas->w && y0 + px < atlas->h;
    expect(in_bounds);
    if (!in_bounds) {
        test_scope_pop();
        return;
    }

    // Verify 1px transparent gutter around the tile to prevent linear bleed.
    for (uint32_t x = x0 - 1; x <= x0 + px; ++x) {
        expect_eq(image_at((struct image *) atlas, x, y0 - 1)->a, 0U);
        expect_eq(image_at((struct image *) atlas, x, y0 + px)->a, 0U);
    }
    for (uint32_t y = y0; y < y0 + px; ++y) {
        expect_eq(image_at((struct image *) atlas, x0 - 1, y)->a, 0U);
        expect_eq(image_at((struct image *) atlas, x0 + px, y)->a, 0U);
    }

    size_t opaque = 0;
    bool has_rgb_variation = false;
    for (uint32_t y = y0; y < y0 + px; ++y) {
        for (uint32_t x = x0; x < x0 + px; ++x) {
            struct rgba c = *image_at((struct image *) atlas, x, y);
            if (c.a == 0) continue;
            ++opaque;
            if (!is_color) {
                expect_eq(c.r, 255U);
                expect_eq(c.g, 255U);
                expect_eq(c.b, 255U);
            }
            else if (c.r != c.g || c.g != c.b) {
                has_rgb_variation = true;
            }
        }
    }
    expect_gt(opaque, 0U);
    if (is_color && px >= 32)
        expect(has_rgb_variation);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_icons_api_contracts(void)
{
    expect_gt((size_t) icon_len, 1U);
    expect(!icon_valid(icon_nil));
    expect(!icon_valid(icon_len));
    expect(!icon_valid((enum icon_id) UINT16_MAX));
    expect(icon_style_valid(icon_style_outline));
    expect(icon_style_valid(icon_style_filled));
    expect(!icon_style_valid(icon_style_len));

    expect(str_is_nil(icon_name(icon_nil)));
    expect(str_is_nil(icon_name(icon_len)));
    expect(!icon_is_color(icon_nil));
    expect(!icon_is_color(icon_len));
    expect(!icon_has_style(icon_nil, icon_style_outline));
    expect(!icon_has_style(icon_sun, icon_style_len));
    expect_eq(icon_find(str_nil()), icon_nil);
    expect_eq(icon_find(str_lit("no_such_icon")), icon_nil);
}

static void t_icons_db_and_atlas(void)
{
    locus_cleanup(image_free) struct image atlas = image_decode(
            db_icons_atlas, sizeof(db_icons_atlas));
    require(!image_is_nil(atlas));
    expect_eq(atlas.w, db_icons_atlas_w);
    expect_eq(atlas.h, db_icons_atlas_h);

    bool saw_color = false;
    bool saw_mono = false;
    size_t filled_count = 0;
    size_t outline_only = 0;

    for (enum icon_id id = 1; id < icon_len; ++id) {
        expect(icon_valid(id));
        expect(icon_has_style(id, icon_style_outline));

        struct str name = icon_name(id);
        expect(!str_empty(name));
        expect_eq(icon_find(name), id);

        bool is_color = icon_is_color(id);
        if (is_color) saw_color = true;
        else saw_mono = true;

        bool has_filled = icon_has_style(id, icon_style_filled);
        if (has_filled) ++filled_count;
        else ++outline_only;

        const struct icon_db_entry *e = &db_icons[id];
        for (size_t b = 0; b < icon_bucket_len; ++b) {
            uint16_t px = icon_buckets[b];
            struct icon_db_pos p_out = e->pos[icon_style_outline][b];
            struct icon_db_pos p_fill = e->pos[icon_style_filled][b];

            icons_check_tile(test_loc_here(), &atlas, name, is_color, p_out.x, p_out.y, px);
            if (has_filled) {
                expect(p_out.x != p_fill.x || p_out.y != p_fill.y);
                icons_check_tile(test_loc_here(), &atlas, name, is_color, p_fill.x, p_fill.y, px);
            }
            else {
                // Outline-only icons alias their outline tile so filled requests fall back cleanly.
                expect_eq(p_fill.x, p_out.x);
                expect_eq(p_fill.y, p_out.y);
            }
        }
    }

    expect(saw_color);
    expect(saw_mono);
    expect_gt(filled_count, 30U);
    expect_gt(outline_only, 0U);
}

static void t_icons_buckets(void)
{
    const struct engine_scale s10 = { 1.0f, 1.0f };
    const struct engine_scale s125 = { 1.25f, 1.25f };
    const struct engine_scale s15 = { 1.5f, 1.5f };
    const struct engine_scale s20 = { 2.0f, 2.0f };

    icons_check_bucket(test_loc_here(), -4, s10, 16);
    icons_check_bucket(test_loc_here(), 0, s10, 16);
    icons_check_bucket(test_loc_here(), 12, s10, 16);
    icons_check_bucket(test_loc_here(), 16, s10, 16);
    icons_check_bucket(test_loc_here(), 20, s10, 24);
    icons_check_bucket(test_loc_here(), 24, s10, 24);
    icons_check_bucket(test_loc_here(), 32, s10, 32);
    icons_check_bucket(test_loc_here(), 48, s10, 48);
    icons_check_bucket(test_loc_here(), 64, s10, 64);
    icons_check_bucket(test_loc_here(), 256, s10, 64);

    icons_check_bucket(test_loc_here(), 16, s125, 24);
    icons_check_bucket(test_loc_here(), 16, s15, 24);
    icons_check_bucket(test_loc_here(), 16, s20, 32);
    icons_check_bucket(test_loc_here(), 24, s15, 48);
    icons_check_bucket(test_loc_here(), 24, s20, 48);
    icons_check_bucket(test_loc_here(), 32, s20, 64);

    icons_check_bucket(test_loc_here(), 16, (struct engine_scale) { 1.0f, 2.0f }, 32);
    icons_check_bucket(test_loc_here(), 24, (struct engine_scale) { 0.0f, -1.0f }, 24);
    icons_check_bucket(test_loc_here(), 24, (struct engine_scale) { NAN, INFINITY }, 24);
}

static void t_icons_mock_lookup(void)
{
    engine_test_begin();

    struct icon_sprite nil_sp = icon_lookup(icon_nil, icon_style_outline, 24);
    expect_eq(nil_sp.tex, 0U);
    expect_eq(nil_sp.px, 0U);
    expect(uv_is_nil(nil_sp.uv));

    expect_eq(icon_lookup(icon_len, icon_style_outline, 24).px, 0U);
    expect_eq(icon_lookup(icon_sun, icon_style_len, 24).px, 0U);

    struct icon_sprite sp_out = icon_lookup(icon_sun, icon_style_outline, 24);
    struct icon_sprite sp_fill = icon_lookup(icon_sun, icon_style_filled, 24);
    expect_eq(sp_out.tex, 0U);
    expect_eq(sp_out.px, 24U);
    expect_eq(sp_fill.px, 24U);
    expect(!sp_out.color);
    expect(!uv_is_nil(sp_out.uv));
    expect(!uv_is_nil(sp_fill.uv));
    expect(sp_out.uv.u0 != sp_fill.uv.u0 || sp_out.uv.v0 != sp_fill.uv.v0);

    // Single-style icon (multicolor emblem) aliases outline UVs for filled style.
    expect(!icon_has_style(icon_locus_emblem, icon_style_filled));
    struct icon_sprite emb_out = icon_lookup(icon_locus_emblem, icon_style_outline, 32);
    struct icon_sprite emb_fill = icon_lookup(icon_locus_emblem, icon_style_filled, 32);
    expect_eq(emb_out.px, 32U);
    expect(emb_out.color);
    expect_eq(emb_out.uv.u0, emb_fill.uv.u0);
    expect_eq(emb_out.uv.v0, emb_fill.uv.v0);
    expect_eq(emb_out.uv.u1, emb_fill.uv.u1);
    expect_eq(emb_out.uv.v1, emb_fill.uv.v1);

    // Stroke-only mono icons get a distinct synthesized bold filled variant.
    expect(icon_has_style(icon_undo, icon_style_filled));
    struct icon_sprite undo_out = icon_lookup(icon_undo, icon_style_outline, 24);
    struct icon_sprite undo_fill = icon_lookup(icon_undo, icon_style_filled, 24);
    expect(undo_out.uv.u0 != undo_fill.uv.u0 || undo_out.uv.v0 != undo_fill.uv.v0);

    // Safe no-op without GL context.
    render_layer l = render_layer_push(1);
    render_icon(l, icon_sun, make_rect(0, 0, 24, 24), (struct render_icon_opts) {0});
    render_icon(l, icon_sun, make_rect(0, 0, 24, 24), (struct render_icon_opts) {
        .style = icon_style_filled,
    });
    render_icon(l, icon_nil, make_rect(0, 0, 24, 24), (struct render_icon_opts) {0});
    render_layer_pop();

    engine_test_end();
}

static void t_icons_paint_and_blur(void)
{
    engine_test_begin();

    static const struct {
        enum icon_id id;
        struct str name;
    } cases[] = {
        { icon_paint, str_lit("paint") },
        { icon_blur, str_lit("blur") },
    };

    for (size_t i = 0; i < array_len(cases); ++i) {
        test_scope("icon=%.*s", (int) cases[i].name.len, cases[i].name.str) {
            expect(icon_valid(cases[i].id));
            expect_eq(icon_find(cases[i].name), cases[i].id);
            expect(!icon_is_color(cases[i].id));
            expect(icon_has_style(cases[i].id, icon_style_outline));

            struct icon_sprite sp_out = icon_lookup(cases[i].id, icon_style_outline, 24);
            struct icon_sprite sp_fill = icon_lookup(cases[i].id, icon_style_filled, 24);
            expect_eq(sp_out.px, 24U);
            expect_eq(sp_fill.px, 24U);
            expect(!sp_out.color);
            expect(!uv_is_nil(sp_out.uv));
            expect(!uv_is_nil(sp_fill.uv));
        }
    }

    engine_test_end();
}

static void t_icons_gl_render_tint_and_color(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    engine_check_tex_params(
            test_loc_here(), icons.tex, GL_SRGB8_ALPHA8, 1,
            GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE, GL_LINEAR, GL_LINEAR);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    if (!rt) {
        engine_close();
        require_not_null(rt);
    }

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);

    // Top-left: mono outline icon tinted green.
    render_icon(l, icon_rect, make_rect(8, 8, 32, 32), (struct render_icon_opts) {
        .style = icon_style_outline,
        .tint = make_rgba(0, 255, 0, 255),
    });
    // Top-right: mono filled icon tinted red (solid interior -> far more lit pixels).
    render_icon(l, icon_rect, make_rect(72, 8, 32, 32), (struct render_icon_opts) {
        .style = icon_style_filled,
        .tint = make_rgba(255, 0, 0, 255),
    });
    // Bottom-left: non-square rect (64x32) centers a 32x32 square in [16..48, 72..104].
    render_icon(l, icon_rect, make_rect(0, 72, 64, 32), (struct render_icon_opts) {0});
    // Bottom-right: multicolor emblem rendered untinted.
    render_icon(l, icon_locus_emblem, make_rect(72, 72, 48, 48), (struct render_icon_opts) {0});

    // Invalid / empty / overflow calls must safely no-op.
    render_icon(l, icon_nil, make_rect(0, 0, 32, 32), (struct render_icon_opts) {0});
    render_icon(l, icon_len, make_rect(0, 0, 32, 32), (struct render_icon_opts) {0});
    render_icon(l, icon_sun, make_rect(0, 0, 32, 32), (struct render_icon_opts) {
        .style = icon_style_len,
    });
    render_icon(l, icon_sun, make_rect(0, 0, 0, 32), (struct render_icon_opts) {0});
    render_icon(l, icon_sun, make_rect(0, 0, -16, 32), (struct render_icon_opts) {0});
    render_icon(l, icon_sun, make_rect(INT64_MAX - 2, 0, 32, 16), (struct render_icon_opts) {0});

    // All four valid icon draws share one atlas texture and coalesce into one command.
    expect_eq(render_active_pass()->buf[l].cmds.len, 1U);

    render_layer_pop();
    render_target_end();
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    expect(!image_is_nil(out));
    if (!image_is_nil(out)) {
        size_t green_px = icons_check_mono_tint(
                test_loc_here(), &out, make_rect(8, 8, 32, 32), 1, 150);
        expect_gt(green_px, 20U);
        expect_eq(image_at(&out, 24, 24)->g, 0U);

        size_t red_px = icons_check_mono_tint(
                test_loc_here(), &out, make_rect(72, 8, 32, 32), 0, 150);
        expect_gt(red_px, green_px * 2);
        expect_gt(image_at(&out, 88, 24)->r, 240U);

        expect_eq(icons_count_lit(&out, 0, 72, 16, 32, 8), 0U);
        expect_eq(icons_count_lit(&out, 48, 72, 16, 32, 8), 0U);
        expect_gt(icons_count_lit(&out, 16, 72, 32, 32, 150), 20U);

        size_t warm_px = 0, cool_px = 0;
        for (uint32_t y = 72; y < 120; ++y) {
            for (uint32_t x = 72; x < 120; ++x) {
                struct rgba c = *image_at(&out, x, y);
                if (c.r > 180 && c.g > 100 && c.b < 60) ++warm_px;
                if (c.b > c.r + 15 && c.b > 40) ++cool_px;
            }
        }
        expect_gt(warm_px, 10U);
        expect_gt(cool_px, 20U);
    }

    render_target_free(rt);
    engine_close();
}

static void t_icons_gl_opts_and_proj(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(128, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .fmt = render_target_fmt_srgb8,
    });
    if (!rt) {
        engine_close();
        require_not_null(rt);
    }

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);

    // Translucent red + additive blue on same filled rect -> magenta center (~188, 0, 188).
    render_icon(l, icon_rect, make_rect(8, 8, 32, 32), (struct render_icon_opts) {
        .style = icon_style_filled,
        .tint = make_rgba(255, 0, 0, 128),
    });
    render_icon(l, icon_rect, make_rect(8, 8, 32, 32), (struct render_icon_opts) {
        .style = icon_style_filled,
        .tint = make_rgba(0, 0, 255, 128),
        .blend = render_blend_add,
    });

    // Flipped + rotated synthesized-filled icon renders cleanly.
    render_icon(l, icon_undo, make_rect(56, 8, 32, 32), (struct render_icon_opts) {
        .style = icon_style_filled,
        .flip_x = true,
        .flip_y = true,
        .angle = (float) (M_PI * 0.5),
    });

    // Non-finite angle and invalid projection must not corrupt GL state.
    render_icon(l, icon_sun, make_rect(96, 8, 24, 24), (struct render_icon_opts) {
        .angle = NAN,
    });
    render_icon(l, icon_sun, make_rect(0, 64, 32, 32), (struct render_icon_opts) {
        .area = make_render_proj(0.0, 0.0, 0.0, 64.0),
    });

    // Zoomed 2x projection (64x64 logical -> 128x128 physical): 16x16 logical at (8, 40)
    // maps to 32x32 physical at (16, 80) and selects the 32px bucket.
    render_proj_push(make_render_proj(0.0, 0.0, 64.0, 64.0));
    render_icon(l, icon_rect, make_rect(8, 40, 16, 16), (struct render_icon_opts) {
        .style = icon_style_filled,
        .tint = make_rgba(0, 255, 0, 255),
    });
    render_proj_pop();

    render_layer_pop();
    render_target_end();
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    expect(!image_is_nil(out));
    if (!image_is_nil(out)) {
        struct rgba mid = *image_at(&out, 24, 24);
        expect_gt(mid.r, 150U);
        expect_le(mid.g, 2U);
        expect_gt(mid.b, 150U);

        expect_gt(icons_count_lit(&out, 56, 8, 32, 32, 150), 15U);
        expect_gt(icons_check_mono_tint(
                test_loc_here(), &out, make_rect(16, 80, 32, 32), 1, 180), 200U);
    }

    render_target_free(rt);
    engine_close();
}

static void t_icons_gl_hidpi(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .scale = { 2.0f, 2.0f },
        .no_msaa = true,
    })));

    expect_eq(icon_lookup(icon_sun, icon_style_outline, 16).px, 32U);
    expect_eq(icon_lookup(icon_sun, icon_style_filled, 24).px, 48U);
    expect_eq(icon_lookup(icon_sun, icon_style_outline, 32).px, 64U);
    expect_eq(icon_lookup(icon_sun, icon_style_filled, 24).tex, icons.tex);

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(128, 128),
        .area = make_rect(0, 0, 64, 64),
        .scale = { 2.0f, 2.0f },
        .fmt = render_target_fmt_srgb8,
    });
    if (!rt) {
        engine_close();
        require_not_null(rt);
    }

    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_icon(l, icon_sun, make_rect(20, 20, 24, 24), (struct render_icon_opts) {
        .style = icon_style_filled,
    });
    render_layer_pop();
    render_target_end();
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    locus_cleanup(image_free) struct image out = render_target_read(rt);
    expect(!image_is_nil(out));
    if (!image_is_nil(out)) {
        expect_eq(out.w, 128U);
        expect_eq(out.h, 128U);

        // 24x24 logical rect at (20,20) projects to 48x48 physical pixels at (40,40).
        expect_eq(icons_count_lit(&out, 0, 0, 38, 128, 8), 0U);
        expect_eq(icons_count_lit(&out, 90, 0, 38, 128, 8), 0U);
        expect_gt(icons_count_lit(&out, 40, 40, 48, 48, 180), 40U);
    }

    render_target_free(rt);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case icons_tests[] = {
    test_case(icons_api_contracts),
    test_case(icons_db_and_atlas),
    test_case(icons_buckets),
    test_case(icons_mock_lookup),
    test_case(icons_paint_and_blur),
    test_case(icons_gl_render_tint_and_color),
    test_case(icons_gl_opts_and_proj),
    test_case(icons_gl_hidpi),
};
