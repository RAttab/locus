/* fonts_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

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


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void fonts_proportional_vs_mono(void)
{
    engine_test_begin();

    const struct font_spec ui = make_font(font_face_ui, 16);
    const struct font_spec mono = make_font(font_face_mono, 16);

    struct font_metrics ui_m = font_metrics(ui);
    struct font_metrics mono_m = font_metrics(mono);
    expect_gt(ui_m.line_h, 0);
    expect_gt(ui_m.ascent, 0);
    expect_gt(ui_m.space_w, 0);
    expect_gt(ui_m.mono_w, 0);
    expect_ge(ui_m.line_h, ui_m.ascent + ui_m.descent);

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

static void fonts_cursor_and_hit_test(void)
{
    engine_test_begin();

    const struct font_spec spec = make_font(font_face_ui, 16);
    const struct font_metrics m = font_metrics(spec);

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

    // Multiline cursor & hit_test across 3 lines ("ab\nW\nxy").
    const struct str multi = str_lit("ab\nW\nxy");
    unit ab_w = font_measure(spec, str_lit("ab")).w;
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

static void fonts_freetype_faces_and_sizes(void)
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
            struct font_metrics m12 = font_metrics(make_font(faces[i], 12));
            struct font_metrics m16 = font_metrics(make_font(faces[i], 16));
            struct font_metrics m24 = font_metrics(make_font(faces[i], 24));

            expect_gt(m12.line_h, 0);
            expect_gt(m12.ascent, 0);
            expect_gt(m12.space_w, 0);
            expect_gt(m12.mono_w, 0);
            expect_ge(m12.line_h, m12.ascent + m12.descent);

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

static void fonts_dynamic_load_mem_and_file(void)
{
    engine_test_begin();

    const char *path = "res/font/IbmPlexSansRegular.otf";
    struct font_spec ui = make_font(font_face_ui, 16);
    struct font_metrics ui_m = font_metrics(ui);
    const struct str probe = str_lit("iiii WWWW a\xC3\xA9\xE2\x82\xAC");
    struct dim ui_d = font_measure(ui, probe);

    // Load from file path.
    enum font_face file_face = font_load_file(path);
    require(expect_ne(file_face, font_face_nil));
    expect_ge(file_face, font_face_len);
    expect_lt(file_face, font_face_cap);

    struct font_spec file_spec = make_font(file_face, 16);
    struct font_metrics fm = font_metrics(file_spec);
    expect_eq(fm.line_h, ui_m.line_h);
    expect_eq(fm.ascent, ui_m.ascent);
    expect_eq(fm.descent, ui_m.descent);
    expect_eq(fm.space_w, ui_m.space_w);
    expect_eq(fm.mono_w, ui_m.mono_w);
    expect_eq(font_measure(file_spec, probe).w, ui_d.w);
    expect_eq(font_cursor(file_spec, probe, 4).x, font_cursor(ui, probe, 4).x);
    expect_eq(
            font_hit_test(file_spec, probe, make_pos(ui_d.w / 2, 0)),
            font_hit_test(ui, probe, make_pos(ui_d.w / 2, 0)));

    // Load from memory and immediately close the source mapping to verify copy ownership.
    struct mfile mf = mfile_open(path);
    require_not_null(mf.ptr);
    require(expect_gt(mf.len, 0));
    enum font_face mem_face = font_load_mem((const uint8_t *) mf.ptr, mf.len);
    mfile_close(&mf);

    require(expect_ne(mem_face, font_face_nil));
    expect_ne(mem_face, file_face);
    expect_lt(mem_face, font_face_cap);

    struct font_spec mem_spec = make_font(mem_face, 16);
    expect_eq(font_measure(mem_spec, probe).w, ui_d.w);

    // Dynamic faces render cleanly in both raster and SDF modes.
    render_layer l = render_layer_push(2);
    const struct rgba white = make_rgba(255, 255, 255, 255);
    render_text(l, file_spec, white, make_pos(10, 10), str_lit("Ab"));
    render_text(l + 1, make_font_sdf(mem_face, 32), white, make_pos(10, 40), str_lit("Cd"));
    expect_eq(render.buffer[l][render_type_font].verts.len, 8);
    expect_eq(render.buffer[l + 1][render_type_font].verts.len, 8);
    render_layer_pop();
    render_clear();

    // Invalid memory & file inputs return font_face_nil and log diagnostics without aborting.
    char err[512] = {0};
    test_stderr_clear();
    expect_eq(font_load_mem(nullptr, 16), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    static const uint8_t garbage[] = "not a valid opentype font";
    test_stderr_clear();
    expect_eq(font_load_mem(garbage, 0), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    test_stderr_clear();
    expect_eq(font_load_mem(garbage, sizeof(garbage)), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    test_stderr_clear();
    expect_eq(font_load_file(nullptr), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    test_stderr_clear();
    expect_eq(font_load_file(""), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    test_stderr_clear();
    expect_eq(font_load_file("res/font/does_not_exist.otf"), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);

    // Exhaust remaining slots up to font_face_cap and confirm clean rejection when full.
    for (size_t id = (size_t) mem_face + 1; id < (size_t) font_face_cap; ++id) {
        enum font_face extra = font_load_file(path);
        expect_eq(extra, (enum font_face) id);
    }

    test_stderr_clear();
    expect_eq(font_load_file(path), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);
    expect_not_null(strstr(err, "full"));

    test_stderr_clear();
    expect_eq(font_load_mem(garbage, sizeof(garbage)), font_face_nil);
    expect_gt(test_stderr_read(err, sizeof(err)), 0);
    expect_not_null(strstr(err, "full"));

    engine_test_end();
}

static void fonts_freetype_sdf_scaling(void)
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

static void fonts_dpi_and_anisotropic_scale(void)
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

static void fonts_oversized_glyph_and_recovery(void)
{
    engine_test_begin();

    test_stderr_clear();
    render_layer l = render_layer_push(1);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    const struct font_spec huge = make_font(font_face_mono, 4000);
    render_text(l, huge, white, pos_nil(), str_lit("A"));
    expect_eq(render.buffer[l][render_type_font].verts.len, 0);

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

    render_text(l, norm, white, make_pos(10, 10), str_lit("A"));
    require(expect_eq(render.buffer[l][render_type_font].verts.len, 4));

    const struct vertex_font *verts = render.buffer[l][render_type_font].verts.data.font;
    expect_lt(verts[0].uv[0], verts[3].uv[0]);
    expect_lt(verts[0].uv[1], verts[3].uv[1]);

    render_layer_pop();
    render_clear();
    engine_test_end();
}

static void fonts_invalid_utf8_safety(void)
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


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fonts_tests[] = {
    test_case(fonts_proportional_vs_mono),
    test_case(fonts_cursor_and_hit_test),
    test_case(fonts_freetype_faces_and_sizes),
    test_case(fonts_dynamic_load_mem_and_file),
    test_case(fonts_freetype_sdf_scaling),
    test_case(fonts_dpi_and_anisotropic_scale),
    test_case(fonts_oversized_glyph_and_recovery),
    test_case(fonts_invalid_utf8_safety),
};
