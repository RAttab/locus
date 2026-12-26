/* json_test.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void json_check_tree_eq(
        struct test_loc loc,
        const struct json_doc *a, json_node_t na,
        const struct json_doc *b, json_node_t nb)
{
    test_scope_push(loc, "na=%u nb=%u", na, nb);

    struct frame { json_node_t a, b; bool is_obj; };
    struct frame stack[json_depth_max + 2] = { { na, nb, false } };
    size_t sp = 1;
    size_t cap = array_len(stack);

    while (sp > 0 && !test_failed()) {
        struct frame f = stack[--sp];
        if (f.a == json_node_nil && f.b == json_node_nil) continue;
        expect_ne(f.a, json_node_nil);
        expect_ne(f.b, json_node_nil);
        if (f.a == json_node_nil || f.b == json_node_nil) continue;

        if (f.is_obj)
            expect(str_eq(json_key(a, f.a), json_key(b, f.b)));

        // Advance sibling iterator in-place so stack depth stays O(nesting depth).
        json_node_t sa = json_next(a, f.a);
        json_node_t sb = json_next(b, f.b);
        if (sa != json_node_nil || sb != json_node_nil)
            stack[sp++] = (struct frame) { sa, sb, f.is_obj };

        enum json_type ta = json_type(a, f.a);
        enum json_type tb = json_type(b, f.b);
        expect_eq(ta, tb);
        if (ta != tb) continue;

        switch (ta)
        {
        case json_nil:
        case json_null: { break; }
        case json_bool: {
            bool va = false, vb = false;
            expect(json_as_bool(a, f.a, &va));
            expect(json_as_bool(b, f.b, &vb));
            expect_eq(va, vb);
            break;
        }
        case json_int: {
            int64_t va = 0, vb = 0;
            expect(json_as_i64(a, f.a, &va));
            expect(json_as_i64(b, f.b, &vb));
            expect_eq(va, vb);
            break;
        }
        case json_float: {
            double va = 0.0, vb = 0.0;
            expect(json_as_f64(a, f.a, &va));
            expect(json_as_f64(b, f.b, &vb));
            expect_eq(va, vb);
            break;
        }
        case json_str: {
            struct str sa_v = {0}, sb_v = {0};
            expect(json_as_str(a, f.a, &sa_v));
            expect(json_as_str(b, f.b, &sb_v));
            expect(str_eq(sa_v, sb_v));
            break;
        }
        case json_arr:
        case json_obj: {
            expect_eq(json_len(a, f.a), json_len(b, f.b));
            json_node_t ca = json_first(a, f.a);
            json_node_t cb = json_first(b, f.b);
            if (ca != json_node_nil || cb != json_node_nil) {
                if (sp < cap) stack[sp++] = (struct frame) { ca, cb, ta == json_obj };
                else expect_fail("tree comparison stack overflow");
            }
            break;
        }
        default: { expect_fail("unexpected json_type %u", ta); break; }
        }
    }

    test_scope_pop();
}

static void json_check_roundtrip(struct test_loc loc, struct str src, bool strict)
{
    test_scope_push(loc, "strict=%d src=%.*s", strict, str_fmt_n(src, 48));

    test_stderr_clear();
    locus_cleanup(json_free) struct json_doc doc = {0};
    struct json_opts opts = { .strict = strict, .quiet = false };
    bool ok = json_parse_opts(str_lit("roundtrip.json"), src, opts, &doc);
    expect(ok);
    expect(json_ok(&doc));
    expect_ne(json_root(&doc), json_node_nil);

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    if (ok) {
        locus_cleanup(strbuf_free) struct strbuf out = {0};
        json_write(&doc, json_root(&doc), &out);

        locus_cleanup(json_free) struct json_doc rt = {0};
        struct json_opts sopts = { .strict = true, .quiet = false };
        bool rtok = json_parse_opts(str_lit("rt.json"), strbuf_str(&out), sopts, &rt);
        expect(rtok);
        expect(json_ok(&rt));
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        if (rtok) json_check_tree_eq(loc, &doc, json_root(&doc), &rt, json_root(&rt));
    }

    test_scope_pop();
}

static void json_check_err(
        struct test_loc loc, struct str src, bool strict, size_t exp_row, size_t exp_col)
{
    test_scope_push(loc, "strict=%d src=%.*s", strict, str_fmt_n(src, 48));

    // Quiet mode: populates doc.err without writing to stderr.
    {
        test_stderr_clear();
        locus_cleanup(json_free) struct json_doc doc = {0};
        struct json_opts opts = { .strict = strict, .quiet = true };
        expect(!json_parse_opts(str_lit("bad.json"), src, opts, &doc));
        expect(!json_ok(&doc));
        expect_eq(json_root(&doc), json_node_nil);
        expect(!doc.err.ok);
        expect_eq(doc.err.row, exp_row);
        expect_eq(doc.err.col, exp_col);
        expect_ne(doc.err.msg[0], '\0');

        char err_buf[256] = {0};
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

        // json_free preserves doc.err while leaving no leaks.
        size_t saved_row = doc.err.row, saved_col = doc.err.col;
        json_free(&doc);
        expect(!doc.err.ok);
        expect_eq(doc.err.row, saved_row);
        expect_eq(doc.err.col, saved_col);
        expect_ne(doc.err.msg[0], '\0');
    }

    // Loud mode: writes diagnostic with file, row:col, and message to stderr.
    {
        test_stderr_clear();
        locus_cleanup(json_free) struct json_doc doc = {0};
        struct json_opts opts = { .strict = strict, .quiet = false };
        expect(!json_parse_opts(str_lit("bad.json"), src, opts, &doc));
        expect(!doc.err.ok);
        expect_eq(doc.err.row, exp_row);
        expect_eq(doc.err.col, exp_col);

        char err_buf[512] = {0};
        expect_gt(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        char needle[64] = {0};
        snprintf(needle, sizeof(needle), "bad.json:%zu:%zu:", exp_row, exp_col);
        expect_not_null(strstr(err_buf, needle));
        expect_not_null(strstr(err_buf, doc.err.msg));
    }

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// primitives, strings, & escapes
// -----------------------------------------------------------------------------

static void t_json_primitives_and_numbers(void)
{
    json_check_roundtrip(test_loc_here(), str_lit("null"), true);
    json_check_roundtrip(test_loc_here(), str_lit("true"), true);
    json_check_roundtrip(test_loc_here(), str_lit("false"), true);
    json_check_roundtrip(test_loc_here(), str_lit("0"), true);
    json_check_roundtrip(test_loc_here(), str_lit("-0"), true);
    json_check_roundtrip(test_loc_here(), str_lit("-9223372036854775808"), true);
    json_check_roundtrip(test_loc_here(), str_lit("9223372036854775807"), true);
    json_check_roundtrip(test_loc_here(), str_lit("9223372036854775808"), true);
    json_check_roundtrip(test_loc_here(), str_lit("-9223372036854775809"), true);
    json_check_roundtrip(test_loc_here(), str_lit("1e-500"), true);

    static const char src[] =
            "{"
            "\"n\":null,\"bt\":true,\"bf\":false,"
            "\"z\":0,\"nz\":-0,\"min\":-9223372036854775808,\"max\":9223372036854775807,"
            "\"neg\":-42,\"big\":9223372036854775808,\"f\":3.14159,\"e\":-2.5e+4"
            "}";
    struct str src_str = make_str(src, sizeof(src) - 1);
    locus_cleanup(json_free) struct json_doc doc = {0};
    require(json_parse(src_str, &doc));
    json_node_t root = json_root(&doc);
    expect_eq(json_type(&doc, root), json_obj);
    expect_eq(json_len(&doc, root), 11U);

    expect_eq(json_type(&doc, json_obj_get(&doc, root, str_lit("n"))), json_null);

    bool b = false;
    expect(json_get_bool(&doc, root, str_lit("bt"), &b) && b);
    expect(json_get_bool(&doc, root, str_lit("bf"), &b) && !b);

    int64_t iv = 0;
    uint64_t uv = 0;
    double fv = 0.0;
    expect(json_get_i64(&doc, root, str_lit("z"), &iv) && iv == 0);
    expect(json_get_i64(&doc, root, str_lit("nz"), &iv) && iv == 0);
    expect(json_get_i64(&doc, root, str_lit("min"), &iv) && iv == INT64_MIN);
    expect(json_get_i64(&doc, root, str_lit("max"), &iv) && iv == INT64_MAX);
    expect(json_as_u64(&doc, json_obj_get(&doc, root, str_lit("max")), &uv));
    expect_eq(uv, (uint64_t) INT64_MAX);

    // Negative integer fails json_as_u64 without clobbering output.
    uv = 999U;
    expect(!json_as_u64(&doc, json_obj_get(&doc, root, str_lit("neg")), &uv));
    expect_eq(uv, 999U);

    // Overflowing integer becomes json_float; json_as_f64 accepts both int and float.
    json_node_t big = json_obj_get(&doc, root, str_lit("big"));
    expect_eq(json_type(&doc, big), json_float);
    iv = 123;
    expect(!json_as_i64(&doc, big, &iv));
    expect_eq(iv, 123);
    expect(json_as_f64(&doc, big, &fv));
    expect_near(fv, 9223372036854775808.0, 1e6);

    expect(json_get_f64(&doc, root, str_lit("neg"), &fv));
    expect_near(fv, -42.0, 1e-12);
    expect(json_get_f64(&doc, root, str_lit("f"), &fv));
    expect_near(fv, 3.14159, 1e-12);
    expect(json_get_f64(&doc, root, str_lit("e"), &fv));
    expect_near(fv, -25000.0, 1e-12);

    // Very long float literal (> 256 bytes) succeeds cleanly.
    locus_cleanup(strbuf_free) struct strbuf long_num = {0};
    strbuf_append(&long_num, str_lit("0."));
    strbuf_append_n(&long_num, '0', 300);
    strbuf_append(&long_num, str_lit("5"));
    json_check_roundtrip(test_loc_here(), strbuf_str(&long_num), true);
}

static void t_json_strings_and_escapes(void)
{
    static const char src[] =
            "{"
            "\"empty\":\"\","
            "\"\":\"empty_key\","
            "\"esc\":\"\\\"\\\\\\/\\b\\f\\n\\r\\t\","
            "\"ctrl\":\"\\u0001\\u001f\","
            "\"nul\":\"a\\u0000b\","
            "\"bmp\":\"\\u0041\\u00e9\\u4E2D\","
            "\"emoji\":\"\\uD83D\\uDE00\\uD800\\uDC00\\uDBFF\\uDFFF\","
            "\"utf8\":\"café ☃\""
            "}";
    struct str src_str = make_str(src, sizeof(src) - 1);
    json_check_roundtrip(test_loc_here(), src_str, true);

    locus_cleanup(json_free) struct json_doc doc = {0};
    require(json_parse(src_str, &doc));
    json_node_t root = json_root(&doc);

    struct str s = {0};
    expect(json_get_str(&doc, root, str_lit("empty"), &s) && str_eq(s, str_lit("")));
    expect(json_get_str(&doc, root, str_lit(""), &s) && str_eq(s, str_lit("empty_key")));

    expect(json_get_str(&doc, root, str_lit("esc"), &s));
    expect(str_eq(s, str_lit("\"\\/\b\f\n\r\t")));

    expect(json_get_str(&doc, root, str_lit("ctrl"), &s));
    expect(str_eq(s, str_lit("\x01\x1f")));

    // Embedded NUL byte preserved via str.len.
    expect(json_get_str(&doc, root, str_lit("nul"), &s));
    expect_eq(s.len, 3U);
    expect_mem_eq(s.str, "a\0b", 3U);

    expect(json_get_str(&doc, root, str_lit("bmp"), &s));
    expect(str_eq(s, str_lit("Aé中")));

    expect(json_get_str(&doc, root, str_lit("emoji"), &s));
    expect(str_eq(s, str_lit("\xF0\x9F\x98\x80\xF0\x90\x80\x80\xF4\x8F\xBF\xBF")));

    expect(json_get_str(&doc, root, str_lit("utf8"), &s));
    expect(str_eq(s, str_lit("café ☃")));

    // Check compact json_write output for control chars & escapes.
    locus_cleanup(strbuf_free) struct strbuf out = {0};
    json_write(&doc, json_obj_get(&doc, root, str_lit("nul")), &out);
    expect(str_eq(strbuf_str(&out), str_lit("\"a\\u0000b\"")));
    json_write(&doc, json_obj_get(&doc, root, str_lit("esc")), &out);
    expect(str_eq(strbuf_str(&out), str_lit("\"\\\"\\\\/\\b\\f\\n\\r\\t\"")));
}


// -----------------------------------------------------------------------------
// nesting, query API, & real-world Dungeondraft inputs
// -----------------------------------------------------------------------------

static void t_json_query_and_traversal(void)
{
    static const char src[] =
            "{"
            "\"EmptyArr\":[],"
            "\"EmptyObj\":{},"
            "\"Items\":[10, {\"Name\":\"Torch\",\"Lit\":true,\"Scale\":1.5}, \"end\"]"
            "}";
    struct str src_str = make_str(src, sizeof(src) - 1);
    json_check_roundtrip(test_loc_here(), src_str, true);

    locus_cleanup(json_free) struct json_doc doc = {0};
    require(json_parse(src_str, &doc));
    json_node_t root = json_root(&doc);

    expect_eq(json_type(nullptr, 0), json_nil);
    expect_eq(json_len(nullptr, 0), 0U);
    expect_eq(json_first(&doc, json_node_nil), json_node_nil);
    expect_eq(json_next(&doc, json_node_nil), json_node_nil);
    expect(str_is_nil(json_key(&doc, root)));

    json_node_t empty_arr = json_obj_get(&doc, root, str_lit("EmptyArr"));
    json_node_t empty_obj = json_obj_get_ci(&doc, root, str_lit("emptyobj"));
    expect_eq(json_type(&doc, empty_arr), json_arr);
    expect_eq(json_len(&doc, empty_arr), 0U);
    expect_eq(json_first(&doc, empty_arr), json_node_nil);
    expect_eq(json_arr_at(&doc, empty_arr, 0), json_node_nil);
    expect_eq(json_type(&doc, empty_obj), json_obj);
    expect_eq(json_len(&doc, empty_obj), 0U);
    expect_eq(json_obj_get(&doc, empty_obj, str_lit("x")), json_node_nil);

    json_node_t items = json_obj_get_ci(&doc, root, str_lit("items"));
    expect_eq(json_len(&doc, items), 3U);
    expect_eq(json_arr_at(&doc, items, 3), json_node_nil);

    int64_t idx0 = 0;
    expect(json_as_i64(&doc, json_arr_at(&doc, items, 0), &idx0) && idx0 == 10);

    json_node_t obj1 = json_arr_at(&doc, items, 1);
    struct str s = str_lit("keep");
    expect(!json_get_str(&doc, obj1, str_lit("missing"), &s));
    expect(str_eq(s, str_lit("keep")));
    expect(json_get_str(&doc, obj1, str_lit("Name"), &s) && str_eq(s, str_lit("Torch")));

    size_t count = 0;
    json_foreach(&doc, items, it) {
        expect_ne(json_type(&doc, it), json_nil);
        count++;
    }
    expect_eq(count, 3U);
}

static void t_json_dungeondraft_fixtures(void)
{
    // Real-world Dungeondraft pack.json
    static const char pack_json[] =
            "{\r\n"
            "  \"id\": \"2mt.essentials\",\r\n"
            "  \"name\": \"2MT Dungeon Essentials\",\r\n"
            "  \"author\": \"Ross McConnell\",\r\n"
            "  \"version\": \"1.4.2\",\r\n"
            "  \"custom_color_overrides\": {\r\n"
            "    \"enabled\": true,\r\n"
            "    \"min_redness\": 0.15,\r\n"
            "    \"red_tolerance\": 0.25,\r\n"
            "    \"min_saturation\": 0.10\r\n"
            "  }\r\n"
            "}\r\n";
    struct str pack_str = make_str(pack_json, sizeof(pack_json) - 1);
    json_check_roundtrip(test_loc_here(), pack_str, true);

    locus_cleanup(json_free) struct json_doc pack = {0};
    require(json_parse(pack_str, &pack));
    json_node_t root = json_root(&pack);
    struct str author = {0};
    expect(json_get_str(&pack, root, str_lit("author"), &author));
    expect(str_eq(author, str_lit("Ross McConnell")));

    json_node_t cco = json_obj_get(&pack, root, str_lit("custom_color_overrides"));
    bool enabled = false;
    double min_red = 0.0;
    expect(json_get_bool(&pack, cco, str_lit("enabled"), &enabled) && enabled);
    expect(json_get_f64(&pack, cco, str_lit("min_redness"), &min_red));
    expect_near(min_red, 0.15, 1e-12);

    // Real-world default.dungeondraft_tags with CRLF + trailing commas.
    static const char tags_json[] =
            "{\r\n"
            "  \"tags\": {\r\n"
            "    \"Stone\": [\r\n"
            "      \"textures/objects/boulder_01.png\",\r\n"
            "      \"textures/objects/pillar_02.png\",\r\n"
            "    ],\r\n"
            "    \"Furniture\": [\r\n"
            "      \"textures/objects/table.webp\",\r\n"
            "    ],\r\n"
            "  },\r\n"
            "  \"sets\": {\r\n"
            "    \"Cave\": [\"Stone\",],\r\n"
            "  },\r\n"
            "}\r\n";
    struct str tags_str = make_str(tags_json, sizeof(tags_json) - 1);
    json_check_roundtrip(test_loc_here(), tags_str, false);

    // Strict mode rejects trailing commas at exact row:col.
    json_check_err(test_loc_here(), tags_str, true, 5, 39);
    json_check_err(test_loc_here(), str_lit("[1, 2,]"), true, 1, 6);
    json_check_err(test_loc_here(), str_lit("{\"a\":1,}"), true, 1, 7);
}


// -----------------------------------------------------------------------------
// depth limits, malformed inputs, & lifecycle reuse
// -----------------------------------------------------------------------------

static void t_json_depth_and_reuse(void)
{
    // Exactly json_depth_max (256) nested arrays succeeds & round-trips.
    locus_cleanup(strbuf_free) struct strbuf max_in = {0};
    strbuf_append_n(&max_in, '[', json_depth_max);
    strbuf_push(&max_in, '1');
    strbuf_append_n(&max_in, ']', json_depth_max);
    json_check_roundtrip(test_loc_here(), strbuf_str(&max_in), true);

    // Depth > json_depth_max (257) fails cleanly.
    locus_cleanup(strbuf_free) struct strbuf over_in = {0};
    strbuf_append_n(&over_in, '[', json_depth_max + 1);
    strbuf_push(&over_in, '1');
    strbuf_append_n(&over_in, ']', json_depth_max + 1);
    json_check_err(test_loc_here(), strbuf_str(&over_in), true, 1, json_depth_max + 1);

    // Reusing an already-populated struct json_doc frees old allocations cleanly.
    locus_cleanup(json_free) struct json_doc doc = {0};
    expect(json_parse(str_lit("{\"k\":\"value\"}"), &doc));
    expect(json_ok(&doc));
    expect(json_parse(str_lit("[1,2,3]"), &doc));
    expect(json_ok(&doc));
    expect_eq(json_type(&doc, json_root(&doc)), json_arr);
    expect(!json_parse_opts(str_lit("e"), str_lit("{bad"), (struct json_opts) { .quiet = true }, &doc));
    expect(!json_ok(&doc));
    expect(json_parse(str_lit("true"), &doc));
    expect(json_ok(&doc));
}

static void t_json_errors(void)
{
    // Empty & truncated inputs
    json_check_err(test_loc_here(), str_nil(), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("  \r\n  \n "), true, 3, 2);
    json_check_err(test_loc_here(), str_lit("["), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("{\"a\":"), true, 1, 6);
    json_check_err(test_loc_here(), str_lit("\"unterminated"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("\"esc\\"), true, 1, 5);
    json_check_err(test_loc_here(), str_lit("tru"), true, 1, 1);

    // Escapes, surrogates, & unescaped control chars
    json_check_err(test_loc_here(), str_lit("\"\\x20\""), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("\"\\u12\""), true, 1, 4);
    json_check_err(test_loc_here(), str_lit("\"\\u123g\""), true, 1, 7);
    json_check_err(test_loc_here(), str_lit("\"\\uD800\""), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("\"\\uD800x\""), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("\"\\uD800\\u0041\""), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("\"\\uDC00\""), true, 1, 2);
    json_check_err(test_loc_here(), str_lit("\"a\nb\""), true, 1, 3);
    json_check_err(test_loc_here(), str_lit("\"a\tb\""), true, 1, 3);
    json_check_err(test_loc_here(), make_str("\"a\0b\"", 5), true, 1, 3);

    // Bad numbers & non-finite literals
    json_check_err(test_loc_here(), str_lit("+1"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit(".5"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("1."), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("-.5"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("-"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("01"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("-01"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("1e"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("1e+"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("1e500"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("-1e500"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("NaN"), true, 1, 1);
    json_check_err(test_loc_here(), str_lit("Infinity"), true, 1, 1);

    // Trailing tokens & malformed containers (even in tolerant mode)
    json_check_err(test_loc_here(), str_lit("{} []"), false, 1, 4);
    json_check_err(test_loc_here(), str_lit("123abc"), false, 1, 4);
    json_check_err(test_loc_here(), str_lit("[,]"), false, 1, 2);
    json_check_err(test_loc_here(), str_lit("[1,,2]"), false, 1, 4);
    json_check_err(test_loc_here(), str_lit("{,}"), false, 1, 2);
    json_check_err(test_loc_here(), str_lit("{\"a\" 1}"), false, 1, 6);
    json_check_err(test_loc_here(), str_lit("{1: 2}"), false, 1, 2);
    json_check_err(test_loc_here(), str_lit("{\r\n  \"a\": 1,\r\n  \"b\": @\r\n}"), false, 3, 8);
}


// -----------------------------------------------------------------------------
// fuzz
// -----------------------------------------------------------------------------

static void json_fuzz_emit_str(struct test_fuzz *fz, struct strbuf *out)
{
    strbuf_push(out, '"');
    size_t n = test_fuzz_len(fz, 0, 16);
    for (size_t i = 0; i < n; ++i) {
        uint64_t kind = test_fuzz_range(fz, 0, 7);
        if (kind == 0) {
            static const char *const esc[] = {
                "\\\"", "\\\\", "\\/", "\\b", "\\f", "\\n", "\\r", "\\t", "\\u0000", "\\u001F",
            };
            strbuf_append_cstr(out, esc[test_fuzz_index(fz, array_len(esc))]);
        }
        else if (kind == 1) {
            strbuf_append(out, str_lit("\\uD83D\\uDE00"));
        }
        else {
            char c = (char) test_fuzz_range(fz, 0x20, 0x7E);
            if (c == '"' || c == '\\') c = 'a';
            strbuf_push(out, c);
        }
    }
    strbuf_push(out, '"');
}

static void json_fuzz_emit_scalar(struct test_fuzz *fz, struct strbuf *out)
{
    uint64_t kind = test_fuzz_range(fz, 0, 4);
    if (kind == 0) { strbuf_append(out, str_lit("null")); }
    else if (kind == 1) {
        strbuf_append(out, test_fuzz_bool(fz) ? str_lit("true") : str_lit("false"));
    }
    else if (kind == 2) {
        int64_t v = test_fuzz_edge_i64(fz);
        strbuf_fmt(out, "%ld", v);
    }
    else if (kind == 3) {
        double v = test_fuzz_f64(fz, -1e6, 1e6);
        strbuf_fmt(out, "%.12g", v);
    }
    else {
        json_fuzz_emit_str(fz, out);
    }
}

static void json_fuzz_gen_doc(
        struct test_fuzz *fz, struct strbuf *out, bool *has_trailing)
{
    *has_trailing = false;
    uint8_t stack[8] = {0};
    bool need_comma[8] = {0};
    size_t sp = 0;

    for (size_t step = 0; step < 32; ++step) {
        if (sp == 0 && step > 0) break;
        if (sp > 0 && need_comma[sp - 1]) strbuf_push(out, ',');
        if (sp > 0 && stack[sp - 1] == 2) {
            json_fuzz_emit_str(fz, out);
            strbuf_push(out, ':');
        }
        if (sp > 0) need_comma[sp - 1] = true;

        bool open_cont = (sp < 4) && test_fuzz_chance(fz, 1, 3);
        if (open_cont) {
            bool is_obj = test_fuzz_bool(fz);
            strbuf_push(out, is_obj ? '{' : '[');
            stack[sp] = is_obj ? 2 : 1;
            need_comma[sp] = false;
            sp++;
            if (test_fuzz_chance(fz, 1, 4)) {
                strbuf_push(out, is_obj ? '}' : ']');
                sp--;
            }
            else {
                continue;
            }
        }
        else {
            json_fuzz_emit_scalar(fz, out);
        }

        while (sp > 0 && test_fuzz_chance(fz, 1, 2)) {
            bool is_obj = (stack[sp - 1] == 2);
            if (need_comma[sp - 1] && test_fuzz_chance(fz, 1, 4)) {
                strbuf_push(out, ',');
                *has_trailing = true;
            }
            strbuf_push(out, is_obj ? '}' : ']');
            sp--;
        }
    }

    while (sp > 0) {
        bool is_obj = (stack[sp - 1] == 2);
        if (need_comma[sp - 1] && test_fuzz_chance(fz, 1, 3)) {
            strbuf_push(out, ',');
            *has_trailing = true;
        }
        strbuf_push(out, is_obj ? '}' : ']');
        sp--;
    }
}

static void json_fuzz_check_err_doc(struct test_loc loc, struct json_doc *doc)
{
    test_scope_push(loc, "err_doc");
    expect(!json_ok(doc));
    expect_eq(json_root(doc), json_node_nil);
    expect(!doc->err.ok);
    expect_ge(doc->err.row, 1U);
    expect_ge(doc->err.col, 1U);
    expect_ne(doc->err.msg[0], '\0');

    size_t r = doc->err.row, c = doc->err.col;
    json_free(doc);
    expect(!doc->err.ok);
    expect_eq(doc->err.row, r);
    expect_eq(doc->err.col, c);
    test_scope_pop();
}

static void json_fuzz_check_bytes(struct test_loc loc, const uint8_t *data, size_t len)
{
    test_scope_push(loc, "len=%zu", len);
    struct str src = make_str((const char *) data, len);

    locus_cleanup(json_free) struct json_doc doc_strict = {0};
    locus_cleanup(json_free) struct json_doc doc_tol = {0};
    struct json_opts os = { .strict = true, .quiet = true };
    struct json_opts ot = { .strict = false, .quiet = true };

    bool ok_s = json_parse_opts(str_lit("fuzz.json"), src, os, &doc_strict);
    bool ok_t = json_parse_opts(str_lit("fuzz.json"), src, ot, &doc_tol);

    char err_buf[256] = {0};
    expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);

    if (ok_s) {
        expect(ok_t);
        expect(json_ok(&doc_strict));
        if (ok_t)
            json_check_tree_eq(loc, &doc_strict, json_root(&doc_strict), &doc_tol, json_root(&doc_tol));
    }
    else {
        json_fuzz_check_err_doc(loc, &doc_strict);
    }

    if (ok_t) {
        expect(json_ok(&doc_tol));
        locus_cleanup(strbuf_free) struct strbuf w1 = {0};
        locus_cleanup(strbuf_free) struct strbuf w2 = {0};
        json_write(&doc_tol, json_root(&doc_tol), &w1);

        locus_cleanup(json_free) struct json_doc doc_rt = {0};
        bool ok_rt = json_parse_opts(str_lit("rt.json"), strbuf_str(&w1), os, &doc_rt);
        expect(ok_rt);
        expect_eq(test_stderr_read(err_buf, sizeof(err_buf)), 0U);
        if (ok_rt) {
            json_check_tree_eq(loc, &doc_tol, json_root(&doc_tol), &doc_rt, json_root(&doc_rt));
            json_write(&doc_rt, json_root(&doc_rt), &w2);
            expect(str_eq(strbuf_str(&w1), strbuf_str(&w2)));
        }
    }
    else {
        json_fuzz_check_err_doc(loc, &doc_tol);
    }

    test_scope_pop();
}

static void t_json_writer(void)
{
    locus_cleanup(strbuf_free) struct strbuf compact = {0};
    struct json_writer w = {0};
    json_writer_init(&w, &compact, false);
    json_w_obj_open(&w);
    json_w_field_null(&w, "nil");
    json_w_field_bool(&w, "ok", true);
    json_w_field_i64(&w, "neg", -42);
    json_w_field_u64(&w, "big", 18446744073709551615ULL);
    json_w_field_f64(&w, "nz", -0.0);
    json_w_field_f64(&w, "pi", 3.14159);
    json_w_field_str(&w, "esc", str_lit("a\"b\\c\nd"));
    json_w_field_cstr(&w, "cstr", "hello");
    json_w_field_arr_open(&w, "empty_arr");
    json_w_arr_close(&w);
    json_w_field_obj_open(&w, "empty_obj");
    json_w_obj_close(&w);
    json_w_field_arr_open(&w, "nums");
    json_w_i64(&w, 1);
    json_w_u64(&w, 2);
    json_w_f64(&w, 2.5);
    json_w_null(&w);
    json_w_bool(&w, false);
    json_w_str(&w, str_lit("x"));
    json_w_arr_close(&w);
    json_w_obj_close(&w);

    static const char expected_compact[] =
        "{\"nil\":null,\"ok\":true,\"neg\":-42,\"big\":18446744073709551615,"
        "\"nz\":0,\"pi\":3.14159,\"esc\":\"a\\\"b\\\\c\\nd\",\"cstr\":\"hello\","
        "\"empty_arr\":[],\"empty_obj\":{},\"nums\":[1,2,2.5,null,false,\"x\"]}";
    expect_str_eq(strbuf_cstr(&compact), expected_compact);

    locus_cleanup(json_free) struct json_doc doc_c = {0};
    expect(json_parse_opts(str_lit("compact.json"), strbuf_str(&compact),
            (struct json_opts) { .strict = true, .quiet = false }, &doc_c));

    // Pretty formatting round-trips identically and avoids whitespace inside {} / [].
    locus_cleanup(strbuf_free) struct strbuf pretty = {0};
    json_writer_init(&w, &pretty, true);
    json_w_obj_open(&w);
    json_w_field_arr_open(&w, "empty");
    json_w_arr_close(&w);
    json_w_field_obj_open(&w, "nested");
    json_w_key(&w, str_lit("v"));
    json_w_arr_open(&w);
    json_w_i64(&w, 7);
    json_w_arr_close(&w);
    json_w_obj_close(&w);
    json_w_obj_close(&w);

    static const char expected_pretty[] =
        "{\n  \"empty\": [],\n  \"nested\": {\n    \"v\": [\n      7\n    ]\n  }\n}";
    expect_str_eq(strbuf_cstr(&pretty), expected_pretty);

    locus_cleanup(json_free) struct json_doc doc_p = {0};
    expect(json_parse_opts(str_lit("pretty.json"), strbuf_str(&pretty),
            (struct json_opts) { .strict = true, .quiet = false }, &doc_p));
}

static void t_json_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        test_stderr_clear();
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            json_fuzz_check_bytes(test_loc_here(), in, len);
            continue;
        }

        // Valid synthesized JSON round-trip (strict & tolerant).
        locus_cleanup(strbuf_free) struct strbuf syn = {0};
        bool has_trailing = false;
        json_fuzz_gen_doc(&fz, &syn, &has_trailing);
        json_fuzz_check_bytes(test_loc_here(), (const uint8_t *) strbuf_cstr(&syn), syn.len);

        locus_cleanup(json_free) struct json_doc syn_doc = {0};
        struct json_opts syn_opts = { .strict = !has_trailing, .quiet = true };
        expect(json_parse_opts(str_lit("syn.json"), strbuf_str(&syn), syn_opts, &syn_doc));

        // Mutated / arbitrary bytes.
        uint8_t buf[512] = {0};
        if (test_fuzz_bool(&fz) && syn.len < sizeof(buf)) {
            memcpy(buf, strbuf_cstr(&syn), syn.len);
            len = test_fuzz_mutate(&fz, buf, syn.len, sizeof(buf));
        }
        else {
            len = test_fuzz_len(&fz, 0, sizeof(buf));
            test_fuzz_bytes(&fz, buf, len);
        }
        json_fuzz_check_bytes(test_loc_here(), buf, len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case json_tests[] = {
    test_case(json_primitives_and_numbers),
    test_case(json_strings_and_escapes),
    test_case(json_query_and_traversal),
    test_case(json_dungeondraft_fixtures),
    test_case(json_depth_and_reuse),
    test_case(json_errors),
    test_case(json_writer),
    test_fuzz_case(json_fuzz),
};
