/* fonts_test.c
   Rémi Attab (remi.attab@gmail.com), 30 Nov 2026
   FreeBSD-style copyright and disclaimer apply
*/

// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void fonts_setup_proportional_overrides(void)
{
    font_test_set_metrics((struct font_metrics) {
        .line_h = 20,
        .ascent = 15,
        .descent = 5,
        .space_w = 6,
        .mono_w = 10,
    });
    font_test_set_advance('i', 4);
    font_test_set_advance('W', 14);
    font_test_set_advance('A', 10);
    font_test_set_advance('V', 10);
    font_test_set_advance(0x00E9, 9); // U+00E9 'é'
    font_test_set_kerning('A', 'V', -2);
}

static void fonts_check_hit_case(
        struct test_loc loc,
        struct font_spec spec,
        struct str s,
        unit x,
        size_t exp)
{
    test_scope_push(loc, "x=%ld s='%.*s'", x, (int) s.len, s.str ? s.str : "");
    expect_eq(font_hit_test(spec, s, x), exp);
    test_scope_pop();
}

static void fonts_check_cursor_case(
        struct test_loc loc,
        struct font_spec spec,
        struct str s,
        size_t off,
        unit exp)
{
    test_scope_push(loc, "off=%zu s='%.*s'", off, (int) s.len, s.str ? s.str : "");
    expect_eq(font_cursor_x(spec, s, off), exp);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void fonts_override_metrics_and_measure(void)
{
    engine_test_begin();
    fonts_setup_proportional_overrides();

    const struct font_spec spec = make_font(font_face_ui, 16);
    struct font_metrics m = font_metrics(spec);
    expect_eq(m.line_h, 20);
    expect_eq(m.ascent, 15);
    expect_eq(m.descent, 5);
    expect_eq(m.space_w, 6);
    expect_eq(m.mono_w, 10);

    // Empty string has 0 width and 1 line height.
    struct dim empty_d = font_measure(spec, str_nil());
    expect_eq(empty_d.w, 0);
    expect_eq(empty_d.h, 20);

    // "AV iW": 10 + (-2 + 10) + 6 + 4 + 14 = 42.
    struct dim d1 = font_measure(spec, str_lit("AV iW"));
    expect_eq(d1.w, 42);
    expect_eq(d1.h, 20);

    // Multiline picks max width across lines and multiplies line_h.
    struct dim d2 = font_measure(spec, str_lit("i\nWW\nAV"));
    expect_eq(d2.w, 28);
    expect_eq(d2.h, 60);

    // Control characters < 0x20 (except '\n') do not contribute width.
    struct dim d_ctrl = font_measure(spec, str_lit("i\t\rW"));
    expect_eq(d_ctrl.w, 18);
    expect_eq(d_ctrl.h, 20);

    engine_test_end();
}

static void fonts_override_cursor_and_hit_test(void)
{
    engine_test_begin();
    fonts_setup_proportional_overrides();

    const struct font_spec spec = make_font(font_face_ui, 16);

    // "a\xC3\xA9W": 'a'(10, 1 byte), 'é'(9, 2 bytes), 'W'(14, 1 byte) -> total 33
    const struct str utf8 = str_lit("a\xC3\xA9W");
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 0, 0);
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 1, 10);
    // Offset 2 falls inside 2-byte 'é' -> must stop before it.
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 2, 10);
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 3, 19);
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 4, 33);
    fonts_check_cursor_case(test_loc_here(), spec, utf8, 99, 33);

    // Kerning pair in cursor_x: "AV" -> A(10), AV(-2 + 10 = 8) -> 18.
    fonts_check_cursor_case(test_loc_here(), spec, str_lit("AV"), 1, 10);
    fonts_check_cursor_case(test_loc_here(), spec, str_lit("AV"), 2, 18);

    // Hit test edge cases: negative, zero, empty, past end.
    fonts_check_hit_case(test_loc_here(), spec, str_nil(), 10, 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, -15, 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 0, 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 1000, utf8.len);

    // Midpoint rounding on 'W' (width 14 -> midpoint at 7): 6 -> 0, 7 -> 1.
    fonts_check_hit_case(test_loc_here(), spec, str_lit("W"), 6, 0);
    fonts_check_hit_case(test_loc_here(), spec, str_lit("W"), 7, 1);

    // UTF-8 boundaries in "a\xC3\xA9W":
    // 'a': [0, 10) mid 5 -> x=4 => 0, x=5 => 1
    // 'é': [10, 19) mid 14.5 -> x=14 => 1, x=15 => 3
    // 'W': [19, 33) mid 26 -> x=25 => 3, x=26 => 4
    fonts_check_hit_case(test_loc_here(), spec, utf8, 4, 0);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 5, 1);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 14, 1);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 15, 3);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 25, 3);
    fonts_check_hit_case(test_loc_here(), spec, utf8, 26, 4);

    engine_test_end();
}

static void fonts_freetype_faces_and_sizes(void)
{
    engine_test_begin();
    font_test_clear_overrides();

    static const enum font_face faces[] = {
        font_face_ui,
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
            expect_eq(d_one.h, m16.line_h);
            expect_eq(d_one.w, 5 * m16.mono_w);
            expect_eq(d_two.h, 2 * m16.line_h);
            expect_gt(d_two.w, d_one.w);

            const struct str sample = str_lit("ab\xC3\xA9" "cd");
            static const size_t offs[] = { 0, 1, 2, 4, 5, 6 };
            for (size_t k = 0; k < array_len(offs); ++k) {
                unit cx = font_cursor_x(s16, sample, offs[k]);
                expect_eq(font_hit_test(s16, sample, cx), offs[k]);
            }
        }
    }

    engine_test_end();
}

static void fonts_freetype_sdf_scaling(void)
{
    engine_test_begin();
    font_test_clear_overrides();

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

    // SDF cursor_x and hit_test across UTF-8 codepoints and boundary x.
    const struct str sample = str_lit("ab\xC3\xA9" "cd");
    static const size_t offs[] = { 0, 1, 2, 4, 5, 6 };
    for (size_t i = 0; i < array_len(offs); ++i) {
        unit cx16 = font_cursor_x(s16, sample, offs[i]);
        unit cx32 = font_cursor_x(s32, sample, offs[i]);
        expect_eq(font_hit_test(s16, sample, cx16), offs[i]);
        expect_eq(font_hit_test(s32, sample, cx32), offs[i]);
        if (offs[i] > 0)
            expect_near((double) cx32, (double) cx16 * 2.0, 2.0);
    }
    expect_eq(font_hit_test(s16, sample, -10), 0);
    expect_eq(font_hit_test(s16, sample, 10000), sample.len);

    engine_test_end();
}

static void fonts_dpi_and_anisotropic_scale(void)
{
    engine_test_begin();
    font_test_clear_overrides();

    // 20 px has exact integer advance (12 DIP) across 1x, 1.5x, and 2x scales.
    const struct font_spec s20 = make_font(font_face_mono, 20);
    const struct str text = str_lit("locus 0123");

    engine_test_set_window(
            make_dim(1280, 800), make_dim(1280, 800),
            (struct engine_scale) { 1.0f, 1.0f });
    struct font_metrics m1 = font_metrics(s20);
    struct dim d1 = font_measure(s20, text);

    // Runtime 1x -> 2x scale change preserves logical DIP metrics & advances.
    engine_test_set_window(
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
        engine_test_set_window(
                make_dim(1280, 800),
                make_dim((unit) (1280.0f * aniso[i].x), (unit) (800.0f * aniso[i].y)),
                aniso[i]);

        struct font_metrics ma = font_metrics(s20);
        struct dim da = font_measure(s20, text);
        unit cx = font_cursor_x(s20, text, 5);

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
    font_test_clear_overrides();

    test_stderr_clear();
    render_layer l = render_layer_push(1);
    const struct rgba white = make_rgba(255, 255, 255, 255);

    const struct font_spec huge = make_font(font_face_mono, 4000);
    render_text(l, huge, white, pos_nil(), str_lit("A"));
    expect_eq(render_test_vtx_len(l, render_type_font), 0);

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
    require(expect_eq(render_test_vtx_len(l, render_type_font), 4));

    float uv0[2] = {0}, uv1[2] = {0};
    expect(render_test_font_vtx(l, 0, nullptr, uv0, nullptr, nullptr, nullptr));
    expect(render_test_font_vtx(l, 3, nullptr, uv1, nullptr, nullptr, nullptr));
    expect_lt(uv0[0], uv1[0]);
    expect_lt(uv0[1], uv1[1]);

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

    for (int mode = 0; mode <= 1; ++mode) {
        engine_test_begin();
        if (mode == 1) font_test_clear_overrides();

        const struct font_spec spec = make_font(font_face_mono, 16);
        for (size_t i = 0; i < array_len(bad_inputs); ++i) {
            test_scope("mode=%d case=%zu", mode, i);
            struct str s = bad_inputs[i];

            struct dim d = font_measure(spec, s);
            expect_gt(d.w, 0);
            expect_gt(d.h, 0);

            unit cx = font_cursor_x(spec, s, s.len);
            expect_ge(cx, 0);
            expect_eq(cx, d.w);

            size_t hit0 = font_hit_test(spec, s, 0);
            size_t hit_end = font_hit_test(spec, s, cx + 100);
            expect_eq(hit0, 0);
            expect_eq(hit_end, s.len);
        }

        engine_test_end();
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fonts_tests[] = {
    test_case(fonts_override_metrics_and_measure),
    test_case(fonts_override_cursor_and_hit_test),
    test_case(fonts_freetype_faces_and_sizes),
    test_case(fonts_freetype_sdf_scaling),
    test_case(fonts_dpi_and_anisotropic_scale),
    test_case(fonts_oversized_glyph_and_recovery),
    test_case(fonts_invalid_utf8_safety),
};
