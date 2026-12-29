/* chrome_helpers.h
   Rémi Attab (remi.attab@gmail.com), 29 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// shared chrome/panels/editor test helpers
// -----------------------------------------------------------------------------

static inline void test_chrome_click_pos(struct pos p)
{
    ev_inject_mouse(p, true);
    ev_inject_button(ev_button_left, ev_state_down, ev_mods_nil);
    engine_step();
    ev_inject_button(ev_button_left, ev_state_up, ev_mods_nil);
    engine_step();
}

static inline void test_chrome_drag_at(
        enum ev_button_code btn, struct pos a, struct pos b, enum ev_mods mods)
{
    ev_inject_mouse(a, true);
    ev_inject_button(btn, ev_state_down, mods);
    engine_step();
    ev_inject_mouse(b, true);
    engine_step();
    ev_inject_button(btn, ev_state_up, mods);
    engine_step();
}

static inline void test_chrome_type_str(const char *s)
{
    for (const unsigned char *p = (const unsigned char *) s; *p; ++p)
        ev_inject_text((uint32_t) *p);
    engine_step();
}

static inline void test_chrome_press_key(uint16_t key, enum ev_mods mods)
{
    ev_inject_key(key, ev_state_down, mods);
    engine_step();
    ev_inject_key(key, ev_state_up, mods);
    engine_step();
}

static inline void test_chrome_click_elem(
        struct test_loc loc, enum chrome_view view, const char *elem)
{
    test_scope_push(loc, "click=%s.%s", chrome_view_str(view), elem);
    struct pos p = {0};
    require(chrome_elem_pos(view, make_str_cstr(elem), &p));
    test_chrome_click_pos(p);
    test_scope_pop();
}

static inline void test_chrome_replace_input(
        enum chrome_view view, const char *elem, const char *text)
{
    test_chrome_click_elem(test_loc_here(), view, elem);
    test_chrome_press_key('a', ev_mods_ctrl);
    test_chrome_type_str(text);
}

static inline void test_chrome_pick_dropdown(
        struct test_loc loc, enum chrome_view view, const char *elem, size_t item_ix)
{
    test_scope_push(loc, "dd=%s.%s[%zu]", chrome_view_str(view), elem, item_ix);
    test_chrome_click_elem(loc, view, elem);
    struct rect mr = chrome_elem_rect(view, str_lit("menu"));
    require(expect_gt(mr.w, 0));
    unit y = mr.y + ui_st.menu.pad.h + (unit) item_ix * ui_st.menu.row.h + ui_st.menu.row.h / 2;
    struct pos row_p = make_pos(mr.x + mr.w / 2, y);
    ev_inject_mouse(row_p, true);
    engine_step();
    struct rect mr_hover = chrome_elem_rect(view, str_lit("menu"));
    require(expect_gt(mr_hover.w, 0));
    test_chrome_click_pos(row_p);
    test_scope_pop();
}

static inline void test_chrome_check_view_elems(enum chrome_view view, ui_id_arr *ids)
{
    arr_clear(ids);
    chrome_elem_list(view, ids);
    for (size_t i = 0; i < ids->len; ++i) {
        struct str id = make_str_cstr(ids->v[i]);
        struct rect r = chrome_elem_rect(view, id);
        expect_gt(r.w, 0);
        expect_gt(r.h, 0);
        struct pos p = {0};
        expect(chrome_elem_pos(view, id, &p));
        expect_eq(p.x, r.x + r.w / 2);
        expect_eq(p.y, r.y + r.h / 2);
    }
    expect(rect_is_nil(chrome_elem_rect(view, str_lit("__bogus_fuzz_id__"))));
}

static inline bool test_chrome_rects_differ(
        const struct image *a, const struct image *b, struct rect r)
{
    uint32_t x0 = (uint32_t) locus_max(r.x, (unit) 0);
    uint32_t y0 = (uint32_t) locus_max(r.y, (unit) 0);
    uint32_t x1 = (uint32_t) locus_min(r.x + r.w, (unit) a->w);
    uint32_t y1 = (uint32_t) locus_min(r.y + r.h, (unit) a->h);

    for (uint32_t y = y0; y < y1; ++y) {
        for (uint32_t x = x0; x < x1; ++x) {
            struct rgba pa = *image_at((struct image *) a, x, y);
            struct rgba pb = *image_at((struct image *) b, x, y);
            if (pa.r != pb.r || pa.g != pb.g || pa.b != pb.b || pa.a != pb.a)
                return true;
        }
    }
    return false;
}

static inline void test_chrome_write_png(
        struct test_loc loc, struct str base, const char *rel,
        uint32_t size, struct rgba col)
{
    locus_cleanup(image_free) struct image img = image_new(size, size);
    for (size_t i = 0; i < (size_t) size * size; ++i) img.px[i] = col;
    locus_cleanup(image_buf_free) struct image_buf png = image_encode(
            &img, (struct image_opts) { .format = image_format_png, .lossless = true });
    require(png.data);

    locus_cleanup(strbuf_free) struct strbuf p = {0};
    path_join(&p, base, make_str_cstr(rel));
    require(dir_create_all(path_parent(strbuf_str(&p))));
    test_write_file(loc, strbuf_cstr(&p), png.data, png.len);
}
