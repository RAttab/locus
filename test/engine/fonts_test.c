/* fonts_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct font_metrics fonts_check_metrics(
        struct test_loc loc, struct font_spec spec)
{
    test_scope_push(loc, "face=%u px=%u mode=%u", spec.face, spec.px, spec.mode);
    struct font_metrics m = font_metrics(spec);
    expect_gt(m.line_h, 0);
    expect_gt(m.ascent, 0);
    expect_gt(m.space_w, 0);
    expect_gt(m.mono_w, 0);
    expect_ge(m.line_h, m.ascent + m.descent);
    test_scope_pop();
    return m;
}

static void fonts_check_hit_case(
        struct test_loc loc,
        struct font_spec spec,
        struct str s,
        struct pos pos,
        size_t exp)
{
    test_scope_push(loc, "pos=(%ld,%ld) s='%.*s'", pos.x, pos.y, (int) s.len, s.str ? s.str : "");
    expect_eq(font_hit_test(spec, s, pos), exp);
    test_scope_pop();
}

static void fonts_check_cursor_case(
        struct test_loc loc,
        struct font_spec spec,
        struct str s,
        size_t off,
        struct pos exp)
{
    test_scope_push(loc, "off=%zu s='%.*s'", off, (int) s.len, s.str ? s.str : "");
    struct pos got = font_cursor(spec, s, off);
    expect_eq(got.x, exp.x);
    expect_eq(got.y, exp.y);
    test_scope_pop();
}

static void fonts_check_dynamic_face(
        struct test_loc loc,
        enum font_face face,
        struct font_spec ref,
        struct str probe)
{
    test_scope_push(loc, "face=%u", face);

    expect_ge(face, font_face_len);
    expect_lt(face, UINT16_MAX);

    struct font_spec spec = make_font(face, ref.px);
    struct font_metrics ref_m = font_metrics(ref);
    struct font_metrics fm = fonts_check_metrics(loc, spec);
    expect_eq(fm.line_h, ref_m.line_h);
    expect_eq(fm.ascent, ref_m.ascent);
    expect_eq(fm.descent, ref_m.descent);
    expect_eq(fm.space_w, ref_m.space_w);
    expect_eq(fm.mono_w, ref_m.mono_w);

    struct dim ref_d = font_measure(ref, probe);
    expect_eq(font_measure(spec, probe).w, ref_d.w);
    expect_eq(font_cursor(spec, probe, 4).x, font_cursor(ref, probe, 4).x);
    expect_eq(
            font_hit_test(spec, probe, make_pos(ref_d.w / 2, 0)),
            font_hit_test(ref, probe, make_pos(ref_d.w / 2, 0)));

    // Dynamic faces render cleanly in both raster and SDF modes.
    render_layer l = render_layer_push(2);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_text(l, spec, make_pos(10, 10), str_lit("Ab"),
            (struct render_text_opts) { .fg = white });
    render_text(l + 1, make_font_sdf(face, 32), make_pos(10, 40), str_lit("Cd"),
            (struct render_text_opts) { .fg = white });
    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->buf[l].quads.len, 2);
    expect_eq(pass->buf[l + 1].quads.len, 2);
    render_layer_pop();
    render_clear();

    test_scope_pop();
}

static void fonts_check_load_mem_err(
        struct test_loc loc, const uint8_t *data, size_t len, const char *needle)
{
    test_scope_push(loc, "len=%zu", len);
    char err[512] = {0};
    test_stderr_clear();
    expect_eq(font_load_mem(data, len), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);
    if (needle)
        expect_not_null(strstr(err, needle));
    test_scope_pop();
}

static void fonts_check_load_file_err(
        struct test_loc loc, const char *path, const char *needle)
{
    test_scope_push(loc, "path=%s", path ? path : "(null)");
    char err[512] = {0};
    test_stderr_clear();
    expect_eq(font_load_file(path), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);
    if (needle)
        expect_not_null(strstr(err, needle));
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_fonts_metrics(void)
{
    engine_test_begin();

    (void) fonts_check_metrics(test_loc_here(), make_font(font_face_ui, 16));
    (void) fonts_check_metrics(test_loc_here(), make_font(font_face_mono, 16));

    engine_test_end();
}

static void t_fonts_measure(void)
{
    engine_test_begin();

    const struct font_spec ui = make_font(font_face_ui, 16);
    const struct font_spec mono = make_font(font_face_mono, 16);
    struct font_metrics ui_m = font_metrics(ui);
    struct font_metrics mono_m = font_metrics(mono);

    // Empty string has 0 width and 1 line height.
    struct dim empty_d = font_measure(ui, str_nil());
    expect_eq(empty_d.w, 0);
    expect_eq(empty_d.h, ui_m.line_h);

    // IBM Plex Sans (ui) is proportional; IBM Plex Mono (mono) is fixed-width.
    struct dim ui_narrow = font_measure(ui, str_lit("iiii"));
    struct dim ui_wide = font_measure(ui, str_lit("WWWW"));
    expect_gt(ui_narrow.w, 0);
    expect_lt(ui_narrow.w, ui_wide.w);

    struct dim mono_narrow = font_measure(mono, str_lit("iiii"));
    struct dim mono_wide = font_measure(mono, str_lit("WWWW"));
    expect_eq(mono_narrow.w, 4 * mono_m.mono_w);
    expect_eq(mono_wide.w, 4 * mono_m.mono_w);
    expect_eq(mono_narrow.w, mono_wide.w);

    // Multiline picks max width across lines and multiplies line_h.
    struct dim multi = font_measure(ui, str_lit("i\nWWWW\nAV"));
    expect_eq(multi.w, ui_wide.w);
    expect_eq(multi.h, 3 * ui_m.line_h);

    // Control characters (str_is_ctrl, except '\n') do not contribute width.
    struct dim ctrl = font_measure(ui, str_lit("i\t\r\x7FW"));
    struct dim plain = font_measure(ui, str_lit("iW"));
    expect_eq(ctrl.w, plain.w);
    expect_eq(ctrl.h, ui_m.line_h);

    engine_test_end();
}

static void t_fonts_cursor(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_ui, 16);

    // "a\xC3\xA9\xE2\x82\xACW": 'a'(1B), 'é'(2B), '€'(3B), 'W'(1B).
    const struct str utf8 = str_lit("a\xC3\xA9\xE2\x82\xACW");
    unit x0 = font_cursor(spec, utf8, 0).x;
    unit x1 = font_cursor(spec, utf8, 1).x;
    unit x3 = font_cursor(spec, utf8, 3).x;
    unit x6 = font_cursor(spec, utf8, 6).x;
    unit x7 = font_cursor(spec, utf8, 7).x;
    struct dim total = font_measure(spec, utf8);

    expect_eq(x0, 0);
    expect_lt(x0, x1);
    expect_lt(x1, x3);
    expect_lt(x3, x6);
    expect_lt(x6, x7);
    expect_eq(x7, total.w);

    // Mid-codepoint byte offsets must stop before the incomplete UTF-8 sequence.
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 2, make_pos(x1, 0));
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 4, make_pos(x3, 0));
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 5, make_pos(x3, 0));
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 99, make_pos(total.w, 0));

    engine_test_end();
}

static void t_fonts_hit_test(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_ui, 16);

    // "a\xC3\xA9\xE2\x82\xACW": 'a'(1B), 'é'(2B), '€'(3B), 'W'(1B).
    const struct str utf8 = str_lit("a\xC3\xA9\xE2\x82\xACW");
    unit x0 = font_cursor(spec, utf8, 0).x;
    unit x1 = font_cursor(spec, utf8, 1).x;
    unit x3 = font_cursor(spec, utf8, 3).x;
    unit x6 = font_cursor(spec, utf8, 6).x;
    unit x7 = font_cursor(spec, utf8, 7).x;

    // Hit test edge cases: empty, negative x/y, zero, past end.
    fonts_check_hit_case(test_loc_here(), spec, str_nil(), make_pos(10, 0), 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(-15, 0), 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(10, -5), 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(0, 0), 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(1000, 0), utf8.len);

    // Midpoint rounding on single glyph 'W': left half snaps to 0, right half to 1.
    unit w_adv = font_measure(spec, str_lit("W")).w;
    require(expect_ge(w_adv, 4));
    unit w_mid = w_adv / 2;
    fonts_check_hit_case(test_loc_here(), spec, str_lit("W"), make_pos(w_mid - 1, 0), 0);
    fonts_check_hit_case(test_loc_here(), spec, str_lit("W"), make_pos(w_mid + 1, 0), 1);

    // UTF-8 boundaries in "a\xC3\xA9\xE2\x82\xACW": left/right half of each glyph.
    const struct { unit start; unit end; size_t off_before; size_t off_after; } spans[] = {
        { x0, x1, 0, 1 },
        { x1, x3, 1, 3 },
        { x3, x6, 3, 6 },
        { x6, x7, 6, 7 },
    };
    for (size_t i = 0; i < array_len(spans); ++i) {
        unit mid = (spans[i].start + spans[i].end) / 2;
        fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(mid - 1, 0), spans[i].off_before);
        fonts_check_hit_case(test_loc_here(), spec, utf8, make_pos(mid + 1, 0), spans[i].off_after);
    }

    engine_test_end();
}

static void t_fonts_cursor_hit_multiline(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_ui, 16);
    const struct font_metrics m = font_metrics(spec);

    // Multiline cursor & hit_test across 3 lines ("ab\nW\nxy").
    const struct str multi = str_lit("ab\nW\nxy");
    unit ab_w = font_measure(spec, str_lit("ab")).w;
    unit w_adv = font_measure(spec, str_lit("W")).w;
    unit x_w = font_measure(spec, str_lit("x")).w;
    unit xy_w = font_measure(spec, str_lit("xy")).w;

    fonts_check_cursor_case(test_loc_here(), spec, multi, 0, make_pos(0, 0));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 2, make_pos(ab_w, 0));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 3, make_pos(0, m.line_h));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 4, make_pos(w_adv, m.line_h));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 5, make_pos(0, 2 * m.line_h));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 6, make_pos(x_w, 2 * m.line_h));
    fonts_check_cursor_case(test_loc_here(), spec, multi, 7, make_pos(xy_w, 2 * m.line_h));

    // Round-trip every valid byte offset and check line-end / out-of-bounds y.
    for (size_t off = 0; off <= multi.len; ++off) {
        struct pos c = font_cursor(spec, multi, off);
        fonts_check_hit_case(test_loc_here(), spec, multi, c, off);
    }
    fonts_check_hit_case(test_loc_here(), spec, multi, make_pos(1000, 0), 2);
    fonts_check_hit_case(test_loc_here(), spec, multi, make_pos(-5, m.line_h), 3);
    fonts_check_hit_case(test_loc_here(), spec, multi, make_pos(1000, m.line_h), 4);
    fonts_check_hit_case(test_loc_here(), spec, multi, make_pos(0, 5 * m.line_h), multi.len);

    engine_test_end();
}

static void t_fonts_freetype_faces_and_sizes(void)
{
    engine_test_begin();

    static const enum font_face faces[] = {
        font_face_ui,
        font_face_ui_bold,
        font_face_ui_italic,
        font_face_mono,
        font_face_mono_bold,
        font_face_mono_italic,
    };

    for (size_t i = 0; i < array_len(faces); ++i) {
        test_scope("face=%u", faces[i]) {
            struct font_metrics m12 = fonts_check_metrics(test_loc_here(), make_font(faces[i], 12));
            struct font_metrics m16 = font_metrics(make_font(faces[i], 16));
            struct font_metrics m24 = font_metrics(make_font(faces[i], 24));

            expect_lt(m12.line_h, m16.line_h);
            expect_lt(m16.line_h, m24.line_h);
            expect_lt(m12.mono_w, m16.mono_w);
            expect_lt(m16.mono_w, m24.mono_w);

            const struct font_spec s16 = make_font(faces[i], 16);
            struct dim d_one = font_measure(s16, str_lit("hello"));
            struct dim d_two = font_measure(s16, str_lit("hello\nworld!"));
            expect_gt(d_one.w, 0);
            expect_eq(d_one.h, m16.line_h);
            if (faces[i] >= font_face_mono)
                expect_eq(d_one.w, 5 * m16.mono_w);
            expect_eq(d_two.h, 2 * m16.line_h);
            expect_gt(d_two.w, d_one.w);

            const struct str sample = str_lit("ab\xC3\xA9" "cd");
            static const size_t offs[] = { 0, 1, 2, 4, 5, 6 };
            for (size_t k = 0; k < array_len(offs); ++k) {
                struct pos c = font_cursor(s16, sample, offs[k]);
                expect_eq(font_hit_test(s16, sample, c), offs[k]);
            }
        }
    }

    engine_test_end();
}

static void t_fonts_load_file(void)
{
    engine_test_begin();

    const char *path = "res/font/IbmPlexSansRegular.otf";
    struct font_spec ui = make_font(font_face_ui, 16);
    const struct str probe = str_lit("iiii WWWW a\xC3\xA9\xE2\x82\xAC");

    enum font_face file_face = font_load_file(path);
    require(expect_ne(file_face, font_face_nil));
    fonts_check_dynamic_face(test_loc_here(), file_face, ui, probe);

    enum font_face second = font_load_file(path);
    require(expect_ne(second, font_face_nil));
    expect_ne(second, file_face);

    engine_test_end();
}

static void t_fonts_load_mem(void)
{
    engine_test_begin();

    const char *path = "res/font/IbmPlexSansRegular.otf";
    struct font_spec ui = make_font(font_face_ui, 16);
    const struct str probe = str_lit("iiii WWWW a\xC3\xA9\xE2\x82\xAC");

    // Load from memory and immediately close the source mapping to verify copy ownership.
    struct mfile mf = mfile_open(make_str_cstr(path));
    require_not_null(mf.ptr);
    require(expect_gt(mf.len, 0));
    enum font_face mem_face = font_load_mem(mf.ptr, mf.len);
    mfile_close(&mf);

    require(expect_ne(mem_face, font_face_nil));
    fonts_check_dynamic_face(test_loc_here(), mem_face, ui, probe);

    engine_test_end();
}

static void t_fonts_load_errors_and_dynamic(void)
{
    engine_test_begin();

    const char *path = "res/font/IbmPlexSansRegular.otf";
    struct font_spec ui = make_font(font_face_ui, 16);
    const struct str probe = str_lit("iiii WWWW a\xC3\xA9\xE2\x82\xAC");
    static const uint8_t garbage[] = "not a valid opentype font";

    // Invalid memory & file inputs return font_face_nil and log diagnostics without aborting.
    fonts_check_load_mem_err(test_loc_here(), nullptr, 16, nullptr);
    fonts_check_load_mem_err(test_loc_here(), garbage, 0, nullptr);
    fonts_check_load_mem_err(test_loc_here(), garbage, sizeof(garbage), nullptr);
    fonts_check_load_file_err(test_loc_here(), nullptr, nullptr);
    fonts_check_load_file_err(test_loc_here(), "", nullptr);
    fonts_check_load_file_err(test_loc_here(), "res/font/does_not_exist.otf", nullptr);

    // Load > 16 dynamic faces cleanly to confirm the old static 16-face cap is gone.
    enum font_face last = font_face_nil;
    for (size_t i = 0; i < 24; ++i) {
        enum font_face extra = font_load_file(path);
        expect_eq(extra, (enum font_face) (font_face_len + i));
        last = extra;
    }
    expect_gt(last, 16U);
    fonts_check_dynamic_face(test_loc_here(), last, ui, probe);

    engine_test_end();
}

static void t_fonts_aligned_cursor_and_hit_test(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_mono, 16);
    const struct font_metrics m = font_metrics(spec);
    const struct str multi = str_lit("ab\nWWWWWW\nxy");
    const struct dim box = font_measure(spec, multi);
    const unit ab_w = font_measure(spec, str_lit("ab")).w;
    const unit xy_w = font_measure(spec, str_lit("xy")).w;

    // Left, center, and right line start x offsets for line 0 ("ab", width < box.w).
    const struct
    {
        enum font_align align;
        unit line0_x;
    } cases[] = {
        { font_align_left,   0 },
        { font_align_center, (box.w - ab_w) / 2 },
        { font_align_right,  box.w - ab_w },
    };

    for (size_t c = 0; c < array_len(cases); ++c) {
        test_scope("align=%u", cases[c].align) {
            enum font_align align = cases[c].align;
            struct pos c0 = font_cursor_aligned(spec, multi, 0, align);
            struct pos c2 = font_cursor_aligned(spec, multi, 2, align);
            struct pos c3 = font_cursor_aligned(spec, multi, 3, align);
            expect_near((double) c0.x, (double) cases[c].line0_x, 1.0);
            expect_eq(c0.y, 0);
            expect_near((double) c2.x, (double) (cases[c].line0_x + ab_w), 1.0);
            expect_eq(c2.y, 0);
            expect_eq(c3.x, 0);
            expect_eq(c3.y, m.line_h);

            // Round-trip every byte offset back through font_hit_test_aligned().
            for (size_t off = 0; off <= multi.len; ++off) {
                struct pos cur = font_cursor_aligned(spec, multi, off, align);
                expect_eq(font_hit_test_aligned(spec, multi, cur, align), off);
            }

            // Clicking left of line 0 snaps to 0; clicking past line 0 snaps to '\n' (off 2).
            expect_eq(font_hit_test_aligned(spec, multi, make_pos(-10, 0), align), 0);
            expect_eq(font_hit_test_aligned(spec, multi, make_pos(box.w + 50, 0), align), 2);
            expect_eq(font_hit_test_aligned(spec, multi, make_pos(0, 2 * m.line_h), align), 10);
            expect_eq(font_hit_test_aligned(spec, multi, make_pos(box.w + 50, 2 * m.line_h), align), multi.len);

            unit line2_x = align == font_align_left ? 0
                : (align == font_align_center ? (box.w - xy_w) / 2 : (box.w - xy_w));
            expect_near((double) font_cursor_aligned(spec, multi, 10, align).x, (double) line2_x, 1.0);
        }
    }

    // Empty & nil strings are safe across all 3 alignments in cursor & hit_test.
    const struct str empty_strs[] = { str_nil(), str_lit("") };
    for (size_t e = 0; e < array_len(empty_strs); ++e) {
        for (size_t c = 0; c < array_len(cases); ++c) {
            enum font_align align = cases[c].align;
            struct pos p0 = font_cursor_aligned(spec, empty_strs[e], 0, align);
            struct pos p5 = font_cursor_aligned(spec, empty_strs[e], 5, align);
            expect_eq(p0.x, 0);
            expect_eq(p0.y, 0);
            expect_eq(p5.x, 0);
            expect_eq(p5.y, 0);
            expect_eq(font_hit_test_aligned(spec, empty_strs[e], make_pos(0, 0), align), 0);
            expect_eq(font_hit_test_aligned(spec, empty_strs[e], make_pos(-10, 0), align), 0);
            expect_eq(font_hit_test_aligned(spec, empty_strs[e], make_pos(100, 0), align), 0);
            expect_eq(font_hit_test_aligned(spec, empty_strs[e], make_pos(0, 50), align), 0);
        }
    }

    // Trailing newline empty line cursor shifts according to alignment.
    const struct str trail = str_lit("WWWW\n");
    struct dim tw = font_measure(spec, trail);
    expect_eq(font_cursor_aligned(spec, trail, trail.len, font_align_left).x, 0);
    expect_near((double) font_cursor_aligned(spec, trail, trail.len, font_align_center).x, (double) tw.w * 0.5, 1.0);
    expect_eq(font_cursor_aligned(spec, trail, trail.len, font_align_right).x, tw.w);

    engine_test_end();
}

static void fonts_bbox_of_white_pixels(
        const struct image *img, struct rect *out, size_t *out_count)
{
    uint32_t min_x = img->w, min_y = img->h, max_x = 0, max_y = 0;
    size_t count = 0;
    for (uint32_t y = 0; y < img->h; ++y) {
        for (uint32_t x = 0; x < img->w; ++x) {
            struct rgba p = *image_at((struct image *) img, x, y);
            if (p.r > 20 || p.g > 20 || p.b > 20) {
                min_x = locus_min(min_x, x);
                min_y = locus_min(min_y, y);
                max_x = locus_max(max_x, x);
                max_y = locus_max(max_y, y);
                count++;
            }
        }
    }
    *out_count = count;
    *out = count ? make_rect(min_x, min_y, (max_x - min_x) + 1, (max_y - min_y) + 1) : rect_nil();
}

static void t_fonts_render_aligned_centered_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(256, 128),
        .no_msaa = true,
    })));

    struct render_target *rt = render_target_alloc((struct render_target_opts) {
        .viewport = make_dim(256, 128),
        .fmt = render_target_fmt_srgb8,
    });
    require_not_null(rt);

    const struct font_spec sdf = make_font_sdf(font_face_mono, 24);
    const struct rgba white = rgba_white();

    // 1. Centered + center-aligned multiline SDF text with halo centers around (128, 64).
    render_target_begin(rt, rgba_black());
    render_layer l = render_layer_push(1);
    render_text(l, sdf, make_pos(128, 64), str_lit("MM\nMMMMMM"),
            (struct render_text_opts) {
                .fg = white,
                .halo = make_rgba(20, 40, 220, 255),
                .halo_width = 2.0f,
                .align = font_align_center,
                .centered = true,
            });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image centered_img = render_target_read(rt);
    require(!image_is_nil(centered_img));

    struct rect bounds = {0};
    size_t lit_px = 0;
    fonts_bbox_of_white_pixels(&centered_img, &bounds, &lit_px);
    expect_gt(lit_px, 40U);
    double cx = (double) bounds.x + ((double) bounds.w * 0.5);
    double cy = (double) bounds.y + ((double) bounds.h * 0.5);
    expect_near(cx, 128.0, 4.0);
    expect_near(cy, 64.0, 6.0);

    // 2. Centered + 90-degree rotated SDF text still orbits around (128, 64).
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_text(l, sdf, make_pos(128, 64), str_lit("MMMMMM"),
            (struct render_text_opts) {
                .fg = white,
                .angle = f32_pi * 0.5f,
                .align = font_align_center,
                .centered = true,
            });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image rot_img = render_target_read(rt);
    require(!image_is_nil(rot_img));
    struct rect rot_bounds = {0};
    size_t rot_px = 0;
    fonts_bbox_of_white_pixels(&rot_img, &rot_bounds, &rot_px);
    expect_gt(rot_px, 40U);
    expect_gt(rot_bounds.h, rot_bounds.w);
    expect_near((double) rot_bounds.x + ((double) rot_bounds.w * 0.5), 128.0, 5.0);
    expect_near((double) rot_bounds.y + ((double) rot_bounds.h * 0.5), 64.0, 5.0);

    // 3. Right-aligned multiline text aligns line 0 ("M") to the right edge of line 1 ("MMMM").
    render_target_begin(rt, rgba_black());
    l = render_layer_push(1);
    render_text(l, make_font(font_face_mono, 20), make_pos(20, 10), str_lit("M\nMMMM"),
            (struct render_text_opts) {
                .fg = white,
                .align = font_align_right,
            });
    render_layer_pop();
    render_target_end();

    locus_cleanup(image_free) struct image right_img = render_target_read(rt);
    require(!image_is_nil(right_img));
    struct font_metrics m20 = font_metrics(make_font(font_face_mono, 20));
    uint32_t line0_min_x = right_img.w;
    for (uint32_t y = 10; y < (uint32_t) (10 + m20.line_h); ++y) {
        for (uint32_t x = 0; x < right_img.w; ++x) {
            if (image_at(&right_img, x, y)->r > 32)
                line0_min_x = locus_min(line0_min_x, x);
        }
    }
    expect_gt(line0_min_x, 20U + (uint32_t) (2 * m20.mono_w));

    render_target_free(rt);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_fonts_freetype_sdf_scaling(void)
{
    engine_test_begin();

    const struct font_spec s16 = make_font_sdf(font_face_mono, 16);
    const struct font_spec s32 = make_font_sdf(font_face_mono, 32);
    const struct font_spec s64 = make_font_sdf(font_face_mono, 64);

    struct font_metrics m16 = font_metrics(s16);
    struct font_metrics m32 = font_metrics(s32);
    struct font_metrics m64 = font_metrics(s64);

    expect_gt(m16.line_h, 0);
    expect_lt(m16.line_h, m32.line_h);
    expect_lt(m32.line_h, m64.line_h);
    expect_near((double) m32.line_h, (double) m16.line_h * 2.0, 2.0);
    expect_near((double) m64.line_h, (double) m32.line_h * 2.0, 2.0);
    expect_near((double) m32.mono_w, (double) m16.mono_w * 2.0, 2.0);
    expect_near((double) m64.mono_w, (double) m32.mono_w * 2.0, 2.0);

    const struct str label = str_lit("locus");
    struct dim d16 = font_measure(s16, label);
    struct dim d32 = font_measure(s32, label);
    struct dim d64 = font_measure(s64, label);
    expect_near((double) d32.w, (double) d16.w * 2.0, 3.0);
    expect_near((double) d64.w, (double) d32.w * 2.0, 3.0);
    expect_near((double) d64.w, (double) d16.w * 4.0, 4.0);

    // SDF cursor and hit_test across UTF-8 codepoints and boundary x.
    const struct str sample = str_lit("ab\xC3\xA9" "cd");
    static const size_t offs[] = { 0, 1, 2, 4, 5, 6 };
    for (size_t i = 0; i < array_len(offs); ++i) {
        struct pos c16 = font_cursor(s16, sample, offs[i]);
        struct pos c32 = font_cursor(s32, sample, offs[i]);
        expect_eq(font_hit_test(s16, sample, c16), offs[i]);
        expect_eq(font_hit_test(s32, sample, c32), offs[i]);
        if (offs[i] > 0)
            expect_near((double) c32.x, (double) c16.x * 2.0, 2.0);
    }
    expect_eq(font_hit_test(s16, sample, make_pos(-10, 0)), 0);
    expect_eq(font_hit_test(s16, sample, make_pos(10000, 0)), sample.len);

    engine_test_end();
}

static void t_fonts_dpi_and_anisotropic_scale(void)
{
    engine_test_begin();

    // 20 px has exact integer advance (12 DIP) across 1x, 1.5x, and 2x scales.
    const struct font_spec s20 = make_font(font_face_mono, 20);
    const struct str text = str_lit("locus 0123");

    test_set_window(
            make_dim(1280, 800), make_dim(1280, 800),
            (struct engine_scale) { 1.0f, 1.0f });
    struct font_metrics m1 = font_metrics(s20);
    struct dim d1 = font_measure(s20, text);

    // Runtime 1x -> 2x scale change preserves logical DIP metrics & advances.
    test_set_window(
            make_dim(1280, 800), make_dim(2560, 1600),
            (struct engine_scale) { 2.0f, 2.0f });
    struct font_metrics m2 = font_metrics(s20);
    struct dim d2 = font_measure(s20, text);
    expect_near((double) m2.line_h, (double) m1.line_h, 1.0);
    expect_near((double) m2.mono_w, (double) m1.mono_w, 1.0);
    expect_near((double) d2.w, (double) d1.w, 2.0);

    // Anisotropic scales (scale.x != scale.y) keep logical widths & heights consistent.
    static const struct engine_scale aniso[] = {
        { 2.0f, 1.0f },
        { 1.0f, 2.0f },
        { 1.5f, 2.0f },
    };
    for (size_t i = 0; i < array_len(aniso); ++i) {
        test_scope("scale=(%.1f,%.1f)", aniso[i].x, aniso[i].y);
        test_set_window(
                make_dim(1280, 800),
                make_dim((unit) (1280.0f * aniso[i].x), (unit) (800.0f * aniso[i].y)),
                aniso[i]);

        struct font_metrics ma = font_metrics(s20);
        struct dim da = font_measure(s20, text);
        unit cx = font_cursor(s20, text, 5).x;

        expect_near((double) ma.line_h, (double) m1.line_h, 1.0);
        expect_near((double) ma.mono_w, (double) m1.mono_w, 1.0);
        expect_near((double) da.w, (double) d1.w, 2.0);
        expect_near((double) cx, (double) ma.mono_w * 5.0, 2.0);
    }

    engine_test_end();
}

static void t_fonts_oversized_glyph_and_recovery(void)
{
    engine_test_begin();

    test_stderr_clear();
    render_layer l = render_layer_push(1);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    const struct font_spec huge = make_font(font_face_mono, 4000);
    render_text(l, huge, pos_nil(), str_lit("A"),
            (struct render_text_opts) { .fg = white });
    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->buf[l].quads.len, 0);

    char err[512] = {0};
    size_t n = test_stderr_read(err, sizeof(err));
    expect_gt(n, 0);
    expect_not_null(strstr(err, "exceeds atlas"));

    (void) font_measure(huge, str_lit("A"));

    // Subsequent normal glyph at the same codepoint renders & measures cleanly.
    const struct font_spec norm = make_font(font_face_mono, 16);
    struct dim d = font_measure(norm, str_lit("A"));
    expect_gt(d.w, 0);
    expect_gt(d.h, 0);

    render_text(l, norm, make_pos(10, 10), str_lit("A"),
            (struct render_text_opts) { .fg = white });
    require(expect_eq(pass->buf[l].quads.len, 1));

    const struct gpu_quad *quad = &pass->buf[l].quads.v[0];
    expect_lt(quad->aux0[0], quad->aux0[2]);
    expect_lt(quad->aux0[1], quad->aux0[3]);

    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void t_fonts_invalid_utf8_safety(void)
{
    const struct str bad_inputs[] = {
        str_lit("\x80"),                 // Bare continuation byte
        str_lit("\xC0\xAF"),             // Overlong 2-byte sequence
        str_lit("\xE2\x80"),             // Truncated 3-byte sequence
        str_lit("\xED\xA0\x80"),         // UTF-16 surrogate U+D800
        str_lit("\xF4\x90\x80\x80"),     // Out of range > U+10FFFF
        str_lit("a\xFF" "b"),            // Invalid byte surrounded by ASCII
    };

    static const enum font_face faces[] = { font_face_ui, font_face_mono };
    engine_test_begin();

    for (size_t f = 0; f < array_len(faces); ++f) {
        const struct font_spec spec = make_font(faces[f], 16);
        for (size_t i = 0; i < array_len(bad_inputs); ++i) {
            test_scope("face=%u case=%zu", faces[f], i);
            struct str s = bad_inputs[i];

            struct dim d = font_measure(spec, s);
            expect_gt(d.w, 0);
            expect_gt(d.h, 0);

            unit cx = font_cursor(spec, s, s.len).x;
            expect_ge(cx, 0);
            expect_eq(cx, d.w);

            size_t hit0 = font_hit_test(spec, s, make_pos(0, 0));
            size_t hit_end = font_hit_test(spec, s, make_pos(cx + 100, 0));
            expect_eq(hit0, 0);
            expect_eq(hit_end, s.len);
        }
    }

    engine_test_end();
}

static void t_fonts_notdef_shared(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_ui, 16);
    struct font_metrics m = font_metrics(spec);
    size_t base_list = fonts.glyphs.list.len;
    size_t base_map = fonts.glyphs.map.len;

    render_layer l = render_layer_push(1);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    const struct font_glyph *first_notdef = fonts_glyph(spec, 0xE000);
    require_not_null(first_notdef);
    expect_eq(first_notdef->gid, 0U);

    for (uint32_t cp = 0xE000; cp <= 0xE3E7; ++cp) {
        char buf[4] = {0};
        size_t n = str_utf8_encode(cp, buf);
        struct str s = make_str(buf, n);

        struct dim d = font_measure(spec, s);
        expect_gt(d.w, 0);
        expect_eq(d.h, m.line_h);
        expect_eq(fonts_glyph(spec, cp), first_notdef);

        render_text(l, spec, make_pos(10, 10), s,
                (struct render_text_opts) { .fg = white });
    }

    const struct render_pass *pass = render_active_pass();
    expect_eq(pass->buf[l].quads.len, 1000U);
    expect(!fonts.atlas.full);
    expect_eq(fonts.glyphs.list.len, base_list + 1);
    expect_eq(fonts.glyphs.map.len, base_map + 1);

    render_layer_pop();
    render_clear();
    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static void fonts_check_sdf_solid_interior(enum font_face face_id, const char *sample)
{
    const struct font_spec sdf_spec = make_font_sdf(face_id, font_sdf_px);
    FT_Face face = fonts.ft.faces.v[face_id].face;

    bool seen[128] = {0};
    for (const char *p = sample; *p; ++p) {
        uint32_t cp = (unsigned char) *p;
        if (cp >= 128U || seen[cp]) continue;
        seen[cp] = true;
        size_t before_len = fonts.glyphs.list.len;
        const struct font_glyph *g = fonts_glyph(sdf_spec, cp);
        require_not_null(g);
        if (!g->bmp.w || !g->bmp.h) continue;
        require(expect_eq(fonts.glyphs.list.len, before_len + 1U));

        // Re-fetch the exact SDF bitmap that fonts_glyph() uploaded (scratch holds
        // the latest uploaded glyph rows tightly packed as bmp.w * bmp.h).
        size_t s_len = (size_t) g->bmp.w * (size_t) g->bmp.h;
        uint8_t *sdf_copy = mem_array_alloc_t(*sdf_copy, s_len);
        memcpy(sdf_copy, fonts.atlas.scratch.v, s_len);

        fonts_set_px(face_id, (struct font_cache_px) { font_sdf_px, font_sdf_px });
        FT_UInt gid = FT_Get_Char_Index(face, cp);
        require(expect_eq(FT_Load_Glyph(face, gid, FT_LOAD_NO_HINTING), 0));
        require(expect_eq(FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL), 0));
        const FT_Bitmap *nb = &face->glyph->bitmap;
        int32_t nl = face->glyph->bitmap_left;
        int32_t nt = face->glyph->bitmap_top;

        size_t flipped = 0;
        for (uint32_t y = 0; y < nb->rows; ++y) {
            const uint8_t *row = (nb->pitch >= 0)
                ? (nb->buffer + (ptrdiff_t) y * nb->pitch)
                : (nb->buffer + (ptrdiff_t) (nb->rows - 1U - y) * (-nb->pitch));
            for (uint32_t x = 0; x < nb->width; ++x) {
                if (row[x] < 245U) continue;
                int32_t sx = (int32_t) x + (nl - g->bearing.x);
                int32_t sy = (int32_t) y + (g->bearing.y - nt);
                if (sx < 0 || sy < 0 ||
                    (uint32_t) sx >= g->bmp.w || (uint32_t) sy >= g->bmp.h)
                    continue;
                if (sdf_copy[(size_t) sy * g->bmp.w + (size_t) sx] < 120U)
                    flipped++;
            }
        }
        mem_free(sdf_copy);
        expect_eq(flipped, 0U);
    }
}

static void t_fonts_sdf_no_overlap_artifacts(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(256, 128),
        .no_msaa = true,
    })));
    fonts_init();

    const char *sample = "In the land of great monsters and diseases.";
    fonts_check_sdf_solid_interior(font_face_ui, sample);
    fonts_check_sdf_solid_interior(font_face_ui_italic, sample);

    const char *roboto = "/usr/share/fonts/TTF/RobotoCondensed-Italic.ttf";
    if (file_exists(make_str_cstr(roboto))) {
        enum font_face rf = font_load_file(roboto);
        require(expect_ne(rf, font_face_nil));
        fonts_check_sdf_solid_interior(rf, sample);
    }

    engine_close();
}

static const struct test_case fonts_tests[] = {
    test_case(fonts_metrics),
    test_case(fonts_measure),
    test_case(fonts_cursor),
    test_case(fonts_hit_test),
    test_case(fonts_cursor_hit_multiline),
    test_case(fonts_freetype_faces_and_sizes),
    test_case(fonts_load_file),
    test_case(fonts_load_mem),
    test_case(fonts_load_errors_and_dynamic),
    test_case(fonts_aligned_cursor_and_hit_test),
    test_case(fonts_render_aligned_centered_gl),
    test_case(fonts_sdf_no_overlap_artifacts),
    test_case(fonts_freetype_sdf_scaling),
    test_case(fonts_dpi_and_anisotropic_scale),
    test_case(fonts_oversized_glyph_and_recovery),
    test_case(fonts_invalid_utf8_safety),
    test_case(fonts_notdef_shared),
};
