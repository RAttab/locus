/* atlas_test.c
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// cases
// -----------------------------------------------------------------------------

static void t_atlas_invalid_opts_and_nil(void)
{
    engine_test_begin();

    // Invalid option combinations return nullptr.
    expect_null(render_atlas_alloc((struct render_atlas_opts) { .page_px = 0, .slot_px = 8 }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) { .page_px = 16, .slot_px = 0 }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) { .page_px = 8, .slot_px = 16 }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16, .slot_px = 8, .pad_px = 4,
    }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16, .slot_px = 8, .fmt = (enum render_atlas_fmt) 99,
    }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) {
        .page_px = (uint32_t) INT32_MAX + 1U, .slot_px = 8,
    }));
    expect_null(render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 65536, .slot_px = 1,
    }));

    // Null atlas and nil slot operations are safe no-ops.
    expect_eq(render_atlas_page_count(nullptr), 0U);
    expect_eq(render_atlas_slot_count(nullptr), 0U);
    expect_eq(render_atlas_vram_bytes(nullptr), 0U);
    expect_eq(render_atlas_slot_view(nullptr, 1U).tex, 0U);
    render_atlas_slot_free(nullptr, 1U);
    render_atlas_slot_upload(nullptr, 1U, nullptr);
    render_atlas_free(nullptr);

    // Non-GL mock lifecycle (render_tex_r8_alloc returns 1U without GL context).
    struct render_atlas *a = render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16, .slot_px = 8, .pad_px = 1, .fmt = render_atlas_fmt_r8,
    });
    require_not_null(a);
    expect_eq(render_atlas_page_count(a), 0U);
    expect_eq(render_atlas_slot_count(a), 0U);
    expect_eq(render_atlas_vram_bytes(a), 0U);
    expect_eq(render_atlas_slot_view(a, render_atlas_slot_nil).tex, 0U);
    render_atlas_slot_free(a, render_atlas_slot_nil);

    render_atlas_slot s = render_atlas_slot_alloc(a);
    require(expect_ne(s, render_atlas_slot_nil));
    expect_eq(render_atlas_page_count(a), 1U);
    expect_eq(render_atlas_slot_count(a), 1U);
    expect_eq(render_atlas_vram_bytes(a), 16U * 16U);

    uint8_t px[8 * 8] = {0};
    render_atlas_slot_upload(a, s, px);
    render_atlas_slot_upload(a, s, nullptr);
    render_atlas_slot_upload(a, render_atlas_slot_nil, px);
    render_atlas_slot_free(a, s);
    expect_eq(render_atlas_slot_count(a), 0U);
    render_atlas_free(a);

    engine_test_end();
}

static void t_atlas_paging_and_upload_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 16x16 pages with 8x8 slots (pad=1 -> 6x6 inner rect) hold 2x2 = 4 slots/page.
    struct render_atlas *a = render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16,
        .slot_px = 8,
        .pad_px = 1,
        .fmt = render_atlas_fmt_r8,
    });
    require_not_null(a);

    render_atlas_slot slots[6] = {0};
    for (size_t i = 0; i < array_len(slots); ++i) {
        slots[i] = render_atlas_slot_alloc(a);
        require(expect_ne(slots[i], render_atlas_slot_nil));
    }
    expect_eq(render_atlas_page_count(a), 2U);
    expect_eq(render_atlas_slot_count(a), 6U);
    expect_eq(render_atlas_vram_bytes(a), 2U * 16U * 16U);

    struct render_atlas_view v0 = render_atlas_slot_view(a, slots[0]);
    struct render_atlas_view v1 = render_atlas_slot_view(a, slots[1]);
    struct render_atlas_view v2 = render_atlas_slot_view(a, slots[2]);
    struct render_atlas_view v3 = render_atlas_slot_view(a, slots[3]);
    struct render_atlas_view v4 = render_atlas_slot_view(a, slots[4]);
    struct render_atlas_view v5 = render_atlas_slot_view(a, slots[5]);
    expect_ne(v0.tex, 0U);
    expect_eq(v1.tex, v0.tex);
    expect_eq(v2.tex, v0.tex);
    expect_eq(v3.tex, v0.tex);
    expect_ne(v4.tex, 0U);
    expect_ne(v4.tex, v0.tex);
    expect_eq(v5.tex, v4.tex);

    expect_eq(v0.rect.x, 1); expect_eq(v0.rect.y, 1);
    expect_eq(v0.rect.w, 6); expect_eq(v0.rect.h, 6);
    expect_eq(v1.rect.x, 9); expect_eq(v1.rect.y, 1);
    expect_eq(v2.rect.x, 1); expect_eq(v2.rect.y, 9);
    expect_eq(v3.rect.x, 9); expect_eq(v3.rect.y, 9);
    expect_eq(v4.rect.x, 1); expect_eq(v4.rect.y, 1);
    expect_eq(v5.rect.x, 9); expect_eq(v5.rect.y, 1);

    // Upload distinct 8x8 tile into slot 3 (bottom-right quadrant of page 0) and read back.
    uint8_t tile[8 * 8];
    for (size_t i = 0; i < sizeof(tile); ++i)
        tile[i] = (uint8_t) (64U + i);
    render_atlas_slot_upload(a, slots[3], tile);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);

    uint8_t page0_px[16 * 16] = {0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(v0.tex, 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(page0_px), page0_px);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    for (uint32_t y = 0; y < 16; ++y) {
        for (uint32_t x = 0; x < 16; ++x) {
            uint8_t exp = (x >= 8 && y >= 8) ? tile[(y - 8) * 8 + (x - 8)] : 0U;
            expect_eq(page0_px[y * 16 + x], exp);
        }
    }

    uint32_t t0 = v0.tex, t1 = v4.tex;
    render_atlas_free(a);
    expect(glIsTexture(t0) == GL_FALSE);
    expect(glIsTexture(t1) == GL_FALSE);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}

static void t_atlas_reclaim_and_reuse_gl(void)
{
    require(expect(engine_init_headless((struct engine_headless_opts) {
        .size = make_dim(64, 64),
        .no_msaa = true,
    })));

    // 1. Small page (<= 64 slots/page -> inline struct bits): reclaim extra pages,
    //    keep 1 warm page, and re-materialize dormant pages cleanly.
    struct render_atlas *small = render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 16, .slot_px = 8, .pad_px = 1, .fmt = render_atlas_fmt_r8,
    });
    require_not_null(small);

    render_atlas_slot s[6] = {0};
    for (size_t i = 0; i < array_len(s); ++i)
        s[i] = render_atlas_slot_alloc(small);
    uint32_t p0_tex = render_atlas_slot_view(small, s[0]).tex;
    uint32_t p1_tex = render_atlas_slot_view(small, s[4]).tex;
    expect_eq(render_atlas_page_count(small), 2U);

    render_atlas_slot_free(small, s[4]);
    render_atlas_slot_free(small, s[5]);
    expect_eq(render_atlas_page_count(small), 1U);
    expect_eq(render_atlas_slot_count(small), 4U);
    expect_eq(render_atlas_vram_bytes(small), 16U * 16U);
    expect(glIsTexture(p1_tex) == GL_FALSE);

    for (size_t i = 0; i < 4; ++i)
        render_atlas_slot_free(small, s[i]);
    expect_eq(render_atlas_page_count(small), 1U);
    expect_eq(render_atlas_slot_count(small), 0U);
    expect(glIsTexture(p0_tex) == GL_TRUE);

    for (size_t i = 0; i < 5; ++i)
        s[i] = render_atlas_slot_alloc(small);
    expect_eq(render_atlas_page_count(small), 2U);
    expect_eq(render_atlas_slot_count(small), 5U);
    expect_eq(render_atlas_slot_view(small, s[0]).tex, p0_tex);
    uint32_t p1_tex2 = render_atlas_slot_view(small, s[4]).tex;
    expect_ne(p1_tex2, 0U);
    expect_ne(p1_tex2, p0_tex);

    // Upload & readback a slot on page 1, then reclaim page 0 while page 1 stays live.
    uint8_t tile_p1[8 * 8];
    memset(tile_p1, 0xA5, sizeof(tile_p1));
    render_atlas_slot_upload(small, s[4], tile_p1);
    uint8_t p1_px[16 * 16] = {0};
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTextureImage(p1_tex2, 0, GL_RED, GL_UNSIGNED_BYTE, sizeof(p1_px), p1_px);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    expect_eq(p1_px[0], 0xA5U);
    expect_eq(p1_px[7 * 16 + 7], 0xA5U);
    expect_eq(p1_px[8 * 16 + 8], 0U);

    for (size_t i = 0; i < 4; ++i)
        render_atlas_slot_free(small, s[i]);
    expect_eq(render_atlas_page_count(small), 1U);
    expect_eq(render_atlas_slot_count(small), 1U);
    expect(glIsTexture(p0_tex) == GL_FALSE);
    expect(glIsTexture(p1_tex2) == GL_TRUE);

    // Next 4 allocs fill page 1's remaining 3 slots, then re-materialize dormant page 0.
    for (size_t i = 0; i < 4; ++i)
        s[i] = render_atlas_slot_alloc(small);
    expect_eq(render_atlas_page_count(small), 2U);
    expect_eq(render_atlas_slot_count(small), 5U);
    expect_eq(render_atlas_slot_view(small, s[0]).tex, p1_tex2);
    expect_ne(render_atlas_slot_view(small, s[3]).tex, p1_tex2);
    render_atlas_free(small);

    // 2. Large page (> 64 slots/page -> heap struct bits, e.g. 9x9 = 81 slots/page)
    //    with churn across page boundary + full reclamation back to 1 warm page.
    struct render_atlas *large = render_atlas_alloc((struct render_atlas_opts) {
        .page_px = 36, .slot_px = 4, .pad_px = 0, .fmt = render_atlas_fmt_r8,
    });
    require_not_null(large);

    render_atlas_slot live[100] = {0};
    for (size_t i = 0; i < array_len(live); ++i) {
        live[i] = render_atlas_slot_alloc(large);
        require(expect_ne(live[i], render_atlas_slot_nil));
    }
    expect_eq(render_atlas_page_count(large), 2U);
    expect_eq(render_atlas_slot_count(large), 100U);
    expect_eq(render_atlas_vram_bytes(large), 2U * 36U * 36U);

    // Free every even slot, then reallocate and verify tight packing without a 3rd page.
    for (size_t i = 0; i < array_len(live); i += 2)
        render_atlas_slot_free(large, live[i]);
    expect_eq(render_atlas_slot_count(large), 50U);
    for (size_t i = 0; i < array_len(live); i += 2) {
        live[i] = render_atlas_slot_alloc(large);
        require(expect_ne(live[i], render_atlas_slot_nil));
    }
    expect_eq(render_atlas_page_count(large), 2U);
    expect_eq(render_atlas_slot_count(large), 100U);

    // Free all slots -> reclaimed down to 1 warm page.
    for (size_t i = 0; i < array_len(live); ++i)
        render_atlas_slot_free(large, live[i]);
    expect_eq(render_atlas_page_count(large), 1U);
    expect_eq(render_atlas_slot_count(large), 0U);
    expect_eq(render_atlas_vram_bytes(large), 36U * 36U);

    render_atlas_free(large);
    expect_eq(glGetError(), (GLenum) GL_NO_ERROR);
    engine_close();
}


// -----------------------------------------------------------------------------
// suite
// -----------------------------------------------------------------------------

static const struct test_case atlas_tests[] = {
    test_case(atlas_invalid_opts_and_nil),
    test_case(atlas_paging_and_upload_gl),
    test_case(atlas_reclaim_and_reuse_gl),
};
