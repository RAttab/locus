/* fonts_sys_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void fonts_sys_copy_asset(
        struct test_loc loc,
        struct str src_path,
        struct str dst_dir,
        struct str name,
        const char *opt_rename_13)
{
    test_scope_push(loc, "copy '%.*s' -> '%.*s'", str_fmt(src_path), str_fmt(name));
    locus_cleanup(strbuf_free) struct strbuf buf = {0};
    require(expect(file_read_all(src_path, file_read_default_max, &buf)));

    if (opt_rename_13) {
        // Replace 13-char UTF-16BE "IBM Plex Mono" in OpenType name records in-place.
        static const char orig[] = "IBM Plex Mono";
        uint8_t find_u16[26] = {0};
        uint8_t repl_u16[26] = {0};
        for (size_t i = 0; i < 13; ++i) {
            find_u16[i * 2 + 1] = (uint8_t) orig[i];
            repl_u16[i * 2 + 1] = (uint8_t) opt_rename_13[i];
        }
        size_t hits = 0;
        for (size_t i = 0; i + 26 <= buf.len; ++i) {
            if (memcmp(buf.str + i, find_u16, 26) == 0) {
                memcpy(buf.str + i, repl_u16, 26);
                hits++;
            }
        }
        expect_gt(hits, 0U);
    }

    locus_cleanup(strbuf_free) struct strbuf dst = {0};
    path_join(&dst, dst_dir, name);
    test_write_file(loc, strbuf_cstr(&dst), buf.str, buf.len);
    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_fonts_sys_embedded_and_empty_dirs(void)
{
    engine_test_begin();

    // Passing non-null empty dirs scans zero disk paths and keeps embedded IBM Plex pinned.
    const struct str empty = {0};
    font_sys_set_dirs(&empty, 0);
    font_sys_ensure();
    font_sys_ensure(); // idempotent

    require(expect_eq(font_sys_family_count(), 2));

    struct font_family_info f0 = {0}, f1 = {0}, oob = {0};
    expect(font_sys_family_at(0, &f0));
    expect(font_sys_family_at(1, &f1));
    expect(!font_sys_family_at(2, &oob));

    expect(str_eq(f0.name, str_lit("IBM Plex Sans")));
    expect_eq(f0.style_count, 3);
    expect(f0.embedded);

    expect(str_eq(f1.name, str_lit("IBM Plex Mono")));
    expect_eq(f1.style_count, 3);
    expect(f1.embedded);

    // Styles sorted: Regular, Bold, Italic.
    static const struct
    {
        struct str name;
        enum font_face face;
        bool bold, italic;
    } exp_ui[] = {
        { str_lit("Regular"), font_face_ui,        false, false },
        { str_lit("Bold"),    font_face_ui_bold,   true,  false },
        { str_lit("Italic"),  font_face_ui_italic, false, true  },
    };
    for (size_t i = 0; i < array_len(exp_ui); ++i) {
        struct font_style_info st = {0};
        expect(font_sys_style_at(0, i, &st));
        expect(str_eq(st.name, exp_ui[i].name));
        expect_eq(st.face, exp_ui[i].face);
        expect_eq(st.bold, exp_ui[i].bold);
        expect_eq(st.italic, exp_ui[i].italic);
        expect(st.embedded);
    }

    struct font_style_info st_oob = {0};
    expect(!font_sys_style_at(0, 3, &st_oob));
    expect(!font_sys_style_at(2, 0, &st_oob));

    font_sys_set_dirs(nullptr, 0);
    engine_test_end();
}

static void t_fonts_sys_discovery_dedup_and_resolve(void)
{
    engine_test_begin();

    locus_cleanup(test_tmp_dir_close) struct test_tmp_dir tmp =
        test_tmp_dir_open("locus_fonts_sys_XXXXXX");
    require(tmp.ok);

    locus_cleanup(strbuf_free) struct strbuf user_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf nested_dir = {0};
    locus_cleanup(strbuf_free) struct strbuf sys_dir = {0};
    path_join(&user_dir, make_str_cstr(tmp.path), str_lit("user"));
    path_join(&nested_dir, strbuf_str(&user_dir), str_lit("sub"));
    path_join(&sys_dir, make_str_cstr(tmp.path), str_lit("sys"));
    require(expect(dir_create_all(strbuf_str(&nested_dir))));
    require(expect(dir_create_all(strbuf_str(&sys_dir))));

    // 1. Embedded duplicate on disk must lose to embedded IBM Plex Sans Regular.
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexSansRegular.otf"),
            strbuf_str(&user_dir), str_lit("dup_sans.OTF"), nullptr);

    // 2. Same non-embedded style in user_dir/sub and sys_dir: user_dir must win.
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoBoldItalic.otf"),
            strbuf_str(&nested_dir), str_lit("user_bi.otf"), nullptr);
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoBoldItalic.otf"),
            strbuf_str(&sys_dir), str_lit("sys_bi.otf"), nullptr);

    // 3. Additional IBM Plex Mono styles (Medium & Light) + two renamed families for sorting.
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoMedium.otf"),
            strbuf_str(&sys_dir), str_lit("mono_med.otf"), nullptr);
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoLight.otf"),
            strbuf_str(&sys_dir), str_lit("mono_light.otf"), nullptr);
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoRegular.otf"),
            strbuf_str(&sys_dir), str_lit("zeta.otf"), "Zeta PlexMono");
    fonts_sys_copy_asset(
            test_loc_here(), str_lit("res/font/IbmPlexMonoRegular.otf"),
            strbuf_str(&sys_dir), str_lit("alpha.otf"), "AlphaPlexMono");

    // 4. Corrupt .ttf and unrelated .txt must be ignored safely without failing.
    locus_cleanup(strbuf_free) struct strbuf bad_ttf = {0};
    locus_cleanup(strbuf_free) struct strbuf bad_txt = {0};
    path_join(&bad_ttf, strbuf_str(&user_dir), str_lit("corrupt.ttf"));
    path_join(&bad_txt, strbuf_str(&user_dir), str_lit("readme.txt"));
    test_write_file(test_loc_here(), strbuf_cstr(&bad_ttf), "not-a-ttf", 9);
    test_write_file(test_loc_here(), strbuf_cstr(&bad_txt), "ignored", 7);

    const struct str dirs[] = { strbuf_str(&user_dir), strbuf_str(&sys_dir) };
    font_sys_set_dirs(dirs, array_len(dirs));

    // Pinned embedded families at 0 and 1, then discovered families sorted alphabetically.
    size_t count = font_sys_family_count();
    require(expect_eq(count, 4U));

    struct font_family_info f0 = {0}, f1 = {0}, f2 = {0}, f3 = {0};
    expect(font_sys_family_at(0, &f0));
    expect(font_sys_family_at(1, &f1));
    expect(font_sys_family_at(2, &f2));
    expect(font_sys_family_at(3, &f3));
    expect(str_eq(f0.name, str_lit("IBM Plex Sans")));
    expect(str_eq(f1.name, str_lit("IBM Plex Mono")));
    expect(str_eq(f2.name, str_lit("AlphaPlexMono")));
    expect(str_eq(f3.name, str_lit("Zeta PlexMono")));
    expect_eq(f0.style_count, 3U); // disk dup did not create a 4th Regular style
    expect_eq(f1.style_count, 6U); // Regular, Bold, Italic, Bold Italic, Light, Medium

    // Verify IBM Plex Mono style ordering: Regular, Bold, Italic, Bold Italic, Light, Medium.
    static const struct str mono_styles[] = {
        str_lit("Regular"),
        str_lit("Bold"),
        str_lit("Italic"),
        str_lit("Bold Italic"),
        str_lit("Light"),
        str_lit("Medium"),
    };
    for (size_t i = 0; i < array_len(mono_styles); ++i) {
        struct font_style_info st = {0};
        expect(font_sys_style_at(1, i, &st));
        expect(str_eq(st.name, mono_styles[i]));
    }

    // Non-embedded families after index 1 are strictly sorted case-insensitively.
    for (size_t i = 3; i < count; ++i) {
        struct font_family_info prev = {0}, cur = {0};
        expect(font_sys_family_at(i - 1, &prev));
        expect(font_sys_family_at(i, &cur));
        expect(!prev.embedded);
        expect(!cur.embedded);
        expect_le(str_cmp_ci_tie(prev.name, cur.name), 0);
    }

    // Verify lazy loading & user_dir priority on IBM Plex Mono Bold Italic (style ix 3).
    struct font_style_info bi = {0};
    expect(font_sys_style_at(1, 3, &bi));
    expect(str_eq(bi.name, str_lit("Bold Italic")));
    expect(str_ends_with(bi.path, str_lit("user_bi.otf")));
    expect_eq(bi.face, font_face_nil);
    expect(bi.bold);
    expect(bi.italic);
    expect(!bi.embedded);

    // Resolve case-insensitively; loads face lazily and caches it.
    bool found = false;
    enum font_face bi_face = font_sys_resolve(
            str_lit("ibm plex mono"), str_lit("bold italic"), &found);
    expect(found);
    expect_ge(bi_face, font_face_len);

    struct font_style_info bi_after = {0};
    expect(font_sys_style_at(1, 3, &bi_after));
    expect_eq(bi_after.face, bi_face);

    // Second resolve returns the exact cached enum font_face.
    found = false;
    expect_eq(font_sys_resolve(str_lit("IBM Plex Mono"), str_lit("Bold Italic"), &found), bi_face);
    expect(found);

    // Missing style within a valid family falls back to best matching style in same family.
    found = false;
    enum font_face same_fam = font_sys_resolve(
            str_lit("IBM Plex Mono"), str_lit("Heavy Bold"), &found);
    expect(found);
    expect_eq(same_fam, font_face_mono_bold);

    // Missing family sets *opt_found = false and falls back to IBM Plex Sans UI faces.
    found = true;
    expect_eq(font_sys_resolve(str_lit("No Such Font"), str_lit("Regular"), &found), font_face_ui);
    expect(!found);
    expect_eq(font_sys_resolve(str_lit("No Such Font"), str_lit("Bold"), &found), font_face_ui_bold);
    expect(!found);
    expect_eq(font_sys_resolve(str_lit("No Such Font"), str_lit("Italic"), &found), font_face_ui_italic);
    expect(!found);

    // Verify resolved dynamic face actually measures and renders glyphs.
    struct font_metrics m = font_metrics(make_font(bi_face, 16));
    expect_gt(m.line_h, 0);
    expect_gt(font_measure(make_font(bi_face, 16), str_lit("Test")).w, 0);

    // font_sys_pick_style_ix(): OOB family, exact match, and prefer_bold tie-breaking.
    expect_eq(font_sys_pick_style_ix(9999, str_lit("Regular"), true), SIZE_MAX);
    size_t bold_ix = font_sys_pick_style_ix(0, str_lit("Bold Italic"), true);
    size_t italic_ix = font_sys_pick_style_ix(0, str_lit("Bold Italic"), false);
    struct font_style_info st_b = {0}, st_i = {0};
    expect(font_sys_style_at(0, bold_ix, &st_b));
    expect(font_sys_style_at(0, italic_ix, &st_i));
    expect(str_eq(st_b.name, str_lit("Bold")));
    expect(str_eq(st_i.name, str_lit("Italic")));

    // Deleting a discovered font file before resolve caches load_failed (no repeat retries/stderr).
    locus_cleanup(strbuf_free) struct strbuf del_path = {0};
    path_join(&del_path, strbuf_str(&sys_dir), str_lit("zeta.otf"));
    expect(file_remove(strbuf_str(&del_path)));

    char err_buf[512] = {0};
    test_stderr_clear();
    found = true;
    expect_eq(font_sys_resolve(str_lit("Zeta PlexMono"), str_lit("Regular"), &found), font_face_ui);
    expect(!found);
    expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    test_stderr_clear();
    found = true;
    expect_eq(font_sys_resolve(str_lit("Zeta PlexMono"), str_lit("Regular"), &found), font_face_ui);
    expect(!found);
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    font_sys_set_dirs(nullptr, 0);
    engine_test_end();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case fonts_sys_tests[] = {
    test_case(fonts_sys_embedded_and_empty_dirs),
    test_case(fonts_sys_discovery_dedup_and_resolve),
};
