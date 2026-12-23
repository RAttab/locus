/* b64_test.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static void b64_check_vector(
        struct test_loc loc, struct str raw, struct str exp_b64)
{
    test_scope_push(loc, "raw_len=%zu b64='%.*s'", raw.len, str_fmt(exp_b64));

    expect_eq(b64_encoded_len(raw.len), exp_b64.len);

    locus_cleanup(strbuf_free) struct strbuf enc = {0};
    strbuf_set_cstr(&enc, "stale-prefix");
    b64_encode(raw.str, raw.len, &enc);
    expect_eq(enc.len, exp_b64.len);
    expect_str_eq(strbuf_cstr(&enc), exp_b64.str);

    locus_cleanup(arr_cleanup) u8_arr dec = {0};
    arr_push(&dec, (uint8_t) 0xAA);
    expect(b64_decode(strbuf_str(&enc), &dec));
    expect_eq(dec.len, raw.len);
    if (raw.len) expect_mem_eq(dec.v, raw.str, raw.len);

    test_scope_pop();
}

static void b64_check_roundtrip(
        struct test_loc loc, const uint8_t *raw, size_t len)
{
    test_scope_push(loc, "len=%zu", len);

    locus_cleanup(strbuf_free) struct strbuf enc = {0};
    b64_encode(raw, len, &enc);
    expect_eq(enc.len, b64_encoded_len(len));

    locus_cleanup(arr_cleanup) u8_arr dec = {0};
    expect(b64_decode(strbuf_str(&enc), &dec));
    expect_eq(dec.len, len);
    if (len) expect_mem_eq(dec.v, raw, len);

    test_scope_pop();
}

static void b64_check_invalid(struct test_loc loc, struct str bad)
{
    test_scope_push(loc, "bad='%.*s'", str_fmt(bad));

    locus_cleanup(arr_cleanup) u8_arr dec = {0};
    arr_push(&dec, (uint8_t) 0x55);
    arr_push(&dec, (uint8_t) 0xAA);
    expect(!b64_decode(bad, &dec));
    expect_eq(dec.len, 0);

    test_scope_pop();
}


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_b64_rfc4648_vectors(void)
{
    // RFC 4648 Section 10 test vectors.
    b64_check_vector(test_loc_here(), str_lit(""),       str_lit(""));
    b64_check_vector(test_loc_here(), str_lit("f"),      str_lit("Zg=="));
    b64_check_vector(test_loc_here(), str_lit("fo"),     str_lit("Zm8="));
    b64_check_vector(test_loc_here(), str_lit("foo"),    str_lit("Zm9v"));
    b64_check_vector(test_loc_here(), str_lit("foob"),   str_lit("Zm9vYg=="));
    b64_check_vector(test_loc_here(), str_lit("fooba"),  str_lit("Zm9vYmE="));
    b64_check_vector(test_loc_here(), str_lit("foobar"), str_lit("Zm9vYmFy"));
}

static void t_b64_binary_and_aliasing(void)
{
    // 1, 2, 3, and 256-byte binary payloads covering all 0x00..0xFF byte values.
    uint8_t all[256] = {0};
    for (size_t i = 0; i < sizeof(all); ++i)
        all[i] = (uint8_t) i;

    b64_check_roundtrip(test_loc_here(), nullptr, 0);
    b64_check_roundtrip(test_loc_here(), all, 1);
    b64_check_roundtrip(test_loc_here(), all, 2);
    b64_check_roundtrip(test_loc_here(), all, 3);
    b64_check_roundtrip(test_loc_here(), all, 255);
    b64_check_roundtrip(test_loc_here(), all, sizeof(all));

    // Large payload (> 4 KiB).
    uint8_t large[4099] = {0};
    for (size_t i = 0; i < sizeof(large); ++i)
        large[i] = (uint8_t) ((i * 73U + 19U) & 0xFFU);
    b64_check_roundtrip(test_loc_here(), large, sizeof(large));

    // Self-aliasing: encode from out->str and decode from out->v.
    locus_cleanup(strbuf_free) struct strbuf buf = strbuf_from(str_lit("foobar"));
    b64_encode(buf.str, buf.len, &buf);
    expect_str_eq(strbuf_cstr(&buf), "Zm9vYmFy");

    locus_cleanup(arr_cleanup) u8_arr arr_buf = {0};
    const char *lit = "Zm9vYmFy";
    for (size_t i = 0; lit[i]; ++i) arr_push(&arr_buf, (uint8_t) lit[i]);
    expect(b64_decode(make_str((const char *) arr_buf.v, arr_buf.len), &arr_buf));
    expect_eq(arr_buf.len, 6);
    expect_mem_eq(arr_buf.v, "foobar", 6);
}

static void t_b64_whitespace_and_padding(void)
{
    locus_cleanup(arr_cleanup) u8_arr dec = {0};

    // Whitespace-only decodes to empty.
    expect(b64_decode(str_lit("  \t\r\n "), &dec));
    expect_eq(dec.len, 0);

    // Line-wrapped and space-interleaved valid input (including around padding).
    expect(b64_decode(str_lit(" \nZm9v\r\n YmE\t= \n"), &dec));
    expect_eq(dec.len, 5);
    expect_mem_eq(dec.v, "fooba", 5);

    expect(b64_decode(str_lit("Zg=\n=\r\n"), &dec));
    expect_eq(dec.len, 1);
    expect_mem_eq(dec.v, "f", 1);

    // Canonical zero pad bits succeed; non-canonical pad bits fail.
    expect(b64_decode(str_lit("AA=="), &dec));
    expect_eq(dec.len, 1);
    expect_eq(dec.v[0], 0);
}

static void t_b64_invalid_inputs(void)
{
    // Truncated / missing padding.
    b64_check_invalid(test_loc_here(), str_lit("A"));
    b64_check_invalid(test_loc_here(), str_lit("AA"));
    b64_check_invalid(test_loc_here(), str_lit("AAA"));
    b64_check_invalid(test_loc_here(), str_lit("AA="));
    b64_check_invalid(test_loc_here(), str_lit("Zm9vY"));

    // Invalid '=' positions and lengths.
    b64_check_invalid(test_loc_here(), str_lit("="));
    b64_check_invalid(test_loc_here(), str_lit("=="));
    b64_check_invalid(test_loc_here(), str_lit("==="));
    b64_check_invalid(test_loc_here(), str_lit("===="));
    b64_check_invalid(test_loc_here(), str_lit("A==="));
    b64_check_invalid(test_loc_here(), str_lit("=AAA"));
    b64_check_invalid(test_loc_here(), str_lit("A=AA"));

    // Trailing data after padding (same quantum or next quantum).
    b64_check_invalid(test_loc_here(), str_lit("AA=A"));
    b64_check_invalid(test_loc_here(), str_lit("AA==AAAA"));
    b64_check_invalid(test_loc_here(), str_lit("Zm8=Zm9v"));
    b64_check_invalid(test_loc_here(), str_lit("Zg==\nA"));

    // Non-zero trailing pad bits (RFC 4648 Section 3.5).
    b64_check_invalid(test_loc_here(), str_lit("AB=="));  // 0x01 in low 4 bits of q[1]
    b64_check_invalid(test_loc_here(), str_lit("Zh=="));  // 'f' is Zg==; Zh== has non-zero pad bits
    b64_check_invalid(test_loc_here(), str_lit("AAB="));  // 0x01 in low 2 bits of q[2]
    b64_check_invalid(test_loc_here(), str_lit("Zm9="));  // 'fo' is Zm8=; Zm9= has non-zero pad bit

    // Disallowed characters (URL-safe '-'/'_', NUL, vertical tab, high byte).
    b64_check_invalid(test_loc_here(), str_lit("Zm-v"));
    b64_check_invalid(test_loc_here(), str_lit("Zm_v"));
    b64_check_invalid(test_loc_here(), str_lit("Zm!v"));
    b64_check_invalid(test_loc_here(), str_lit("Zm\x0Bv"));
    b64_check_invalid(test_loc_here(), make_str("Zm\0v", 4));
    b64_check_invalid(test_loc_here(), str_lit("Zm\xFFv"));
}

static void b64_fuzz_verify_valid(
        struct test_fuzz *fz, const uint8_t *raw, size_t len)
{
    locus_cleanup(strbuf_free) struct strbuf enc = {0};
    b64_encode(raw, len, &enc);
    expect_eq(enc.len, b64_encoded_len(len));

    // Optionally interleave ASCII whitespace before decoding.
    static const char ws[] = { ' ', '\t', '\n', '\r' };
    locus_cleanup(strbuf_free) struct strbuf spaced = {0};
    for (size_t i = 0; i < enc.len; ++i) {
        if (test_fuzz_u64(fz) % 7U == 0)
            strbuf_push(&spaced, ws[test_fuzz_u64(fz) % array_len(ws)]);
        strbuf_push(&spaced, enc.str[i]);
    }
    if (test_fuzz_u64(fz) % 3U == 0)
        strbuf_push(&spaced, ws[test_fuzz_u64(fz) % array_len(ws)]);

    locus_cleanup(arr_cleanup) u8_arr dec = {0};
    expect(b64_decode(strbuf_str(&spaced), &dec));
    expect_eq(dec.len, len);
    if (len) expect_mem_eq(dec.v, raw, len);
}

static void b64_fuzz_check_bytes(const char *data, size_t len)
{
    locus_cleanup(arr_cleanup) u8_arr dec = {0};
    arr_push(&dec, (uint8_t) 0x77);
    if (!b64_decode(make_str(data, len), &dec)) {
        expect_eq(dec.len, 0);
        return;
    }

    locus_cleanup(strbuf_free) struct strbuf re_enc = {0};
    b64_encode(dec.v, dec.len, &re_enc);
    locus_cleanup(arr_cleanup) u8_arr re_dec = {0};
    expect(b64_decode(strbuf_str(&re_enc), &re_dec));
    expect_eq(re_dec.len, dec.len);
    if (dec.len) expect_mem_eq(re_dec.v, dec.v, dec.len);
}

static void t_b64_fuzz(void)
{
    locus_cleanup(test_fuzz_close) struct test_fuzz fz = test_fuzz_open(256);
    while (test_fuzz_next(&fz)) {
        const uint8_t *in = nullptr;
        size_t len = 0;
        if (test_fuzz_input(&fz, &in, &len)) {
            b64_fuzz_check_bytes((const char *) in, len);
            continue;
        }

        uint8_t raw[256] = {0};
        size_t raw_len = test_fuzz_len(&fz, 0, sizeof(raw));
        test_fuzz_bytes(&fz, raw, raw_len);
        b64_fuzz_verify_valid(&fz, raw, raw_len);

        char text[256] = {0};
        size_t text_len = test_fuzz_len(&fz, 0, sizeof(text));
        test_fuzz_bytes(&fz, (uint8_t *) text, text_len);
        b64_fuzz_check_bytes(text, text_len);
    }
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case b64_tests[] = {
    test_case(b64_rfc4648_vectors),
    test_case(b64_binary_and_aliasing),
    test_case(b64_whitespace_and_padding),
    test_case(b64_invalid_inputs),
    test_fuzz_case(b64_fuzz),
};
