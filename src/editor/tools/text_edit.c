/* text_edit.c
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers & geometry
// -----------------------------------------------------------------------------

static struct editor_text_edit *text_edit_get(void)
{
    return editor_active ? &editor_active->text_edit : nullptr;
}

static void text_edit_notify_tool(void)
{
    if (!editor_active) return;
    struct editor_tool_slot *slot = &editor_active->tools[session_tool_text];
    if (slot->ops && slot->ops->sync && slot->state)
        slot->ops->sync(slot->state, session_topic_entities);
}

static void text_edit_sel_range(const struct editor_text_edit *te, size_t *out_lo, size_t *out_hi)
{
    size_t a = locus_min(te->anchor, te->buf.len);
    size_t b = locus_min(te->caret, te->buf.len);
    if (out_lo) *out_lo = locus_min(a, b);
    if (out_hi) *out_hi = locus_max(a, b);
}

static bool text_edit_delete_sel(struct editor_text_edit *te)
{
    size_t lo = 0, hi = 0;
    text_edit_sel_range(te, &lo, &hi);
    if (lo == hi) return false;
    strbuf_erase(&te->buf, lo, hi - lo);
    te->caret = lo;
    te->anchor = lo;
    return true;
}

static bool text_edit_insert_cp(struct editor_text_edit *te, uint32_t cp)
{
    if (cp != '\n' && str_is_ctrl(cp)) return false;
    size_t len = str_utf8_len(cp);
    if (!len) return false;

    size_t lo = 0, hi = 0;
    text_edit_sel_range(te, &lo, &hi);
    if ((te->buf.len - (hi - lo)) + len > map_text_max_bytes) return false;

    (void) text_edit_delete_sel(te);
    te->caret += strbuf_insert_utf8(&te->buf, te->caret, cp);
    te->anchor = te->caret;
    te->blink_t0 = sys_now();
    return true;
}

static bool text_edit_insert_str(struct editor_text_edit *te, struct str s)
{
    if (!s.len) return false;
    bool changed = text_edit_delete_sel(te);

    const char *it = s.str;
    const char *end = s.str + s.len;
    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\r') continue;
        if (cp != '\n' && str_is_ctrl(cp)) continue;
        size_t len = str_utf8_len(cp);
        if (!len || te->buf.len + len > map_text_max_bytes) break;
        te->caret += strbuf_insert_utf8(&te->buf, te->caret, cp);
        changed = true;
    }

    te->anchor = te->caret;
    te->blink_t0 = sys_now();
    return changed;
}

static bool text_edit_box_contains(
        const struct editor_text_edit *te, const struct map_text *txt,
        struct pt world, double ppc)
{
    double w = 0.0, h = 0.0;
    editor_text_measure_world(txt, strbuf_str(&te->buf), &w, &h);
    double pad2 = txt->box.enabled ? (2.0 * txt->box.padding * txt->font.size) : 0.0;
    double hit_w = fmax(w + pad2, 0.5 * txt->font.size);
    double hit_h = fmax(h + pad2, txt->font.size);
    double tol_w = f64_is_pos(ppc) ? (8.0 / ppc) : 0.1;
    return map_obb_contains(txt->pos, hit_w, hit_h, txt->angle, world, tol_w);
}

static size_t text_edit_hit_caret(
        const struct editor_text_edit *te, const struct map_text *txt,
        struct pt world, double ppc)
{
    if (!f64_is_pos(ppc)) return te->buf.len;

    struct font_spec spec = editor_text_font_spec(txt, ppc);
    struct str s = strbuf_str(&te->buf);
    struct dim box_px = font_measure(spec, s);
    struct pt sp = session_world_to_screen_pt(txt->pos);
    struct pt wp = session_world_to_screen_pt(world);

    double dx = wp.x - sp.x;
    double dy = wp.y - sp.y;
    double ca = cos(txt->angle), sa = sin(txt->angle);
    double lx = (dx * ca + dy * sa) + 0.5 * (double) box_px.w;
    double ly = (-dx * sa + dy * ca) + 0.5 * (double) box_px.h;

    return font_hit_test_aligned(
            spec, s, make_pos(editor_clamp_screen_px(lx), editor_clamp_screen_px(ly)),
            (enum font_align) txt->font.align);
}


// -----------------------------------------------------------------------------
// public inline text editor API
// -----------------------------------------------------------------------------

bool editor_text_editing(void)
{
    const struct editor_text_edit *te = text_edit_get();
    return te && te->active;
}

map_id editor_text_edit_entity(void)
{
    const struct editor_text_edit *te = text_edit_get();
    return (te && te->active) ? te->entity_id : map_id_nil;
}

struct str editor_text_edit_draft(void)
{
    const struct editor_text_edit *te = text_edit_get();
    return (te && te->active) ? strbuf_str(&te->buf) : str_nil();
}

void editor_text_edit_begin(
        map_id entity_id, bool is_new, bool has_click_world, struct pt click_world)
{
    struct editor_text_edit *te = text_edit_get();
    const struct map *m = session_map();
    if (!te || !m || !entity_id || !editor_entity_unlocked(m, entity_id)) return;

    const struct map_text *txt = map_text_get_c(m, entity_id);
    if (!txt) return;

    if (te->active && te->entity_id == entity_id) {
        ui_focus_reset();
        te->dragging = false;
        te->blink_t0 = sys_now();
        if (has_click_world) {
            size_t pos = text_edit_hit_caret(te, txt, click_world, editor_px_per_cell());
            te->caret = pos;
            te->anchor = pos;
        }
        engine_redraw();
        return;
    }

    if (te->active)
        editor_text_edit_commit();

    ui_focus_reset();
    te->active = true;
    te->entity_id = entity_id;
    te->is_new = is_new;
    te->add_hist = (is_new && session_hist()) ? hist_current(session_hist()) : hist_id_nil;
    te->dragging = false;
    te->blink_t0 = sys_now();

    strbuf_set(&te->buf, strbuf_str(&txt->text));
    strbuf_set(&te->orig, strbuf_str(&txt->text));

    if (has_click_world) {
        size_t pos = text_edit_hit_caret(te, txt, click_world, editor_px_per_cell());
        te->caret = pos;
        te->anchor = pos;
    }
    else {
        te->caret = te->buf.len;
        te->anchor = te->buf.len;
    }

    chrome_workspace_set_text_edit(true);
    text_edit_notify_tool();
    engine_redraw();
}

void editor_text_edit_commit(void)
{
    struct editor_text_edit *te = text_edit_get();
    if (!te || !te->active) return;

    map_id id = te->entity_id;
    bool is_new = te->is_new;
    hist_id add_hist = te->add_hist;

    te->active = false;
    te->entity_id = map_id_nil;
    te->is_new = false;
    te->add_hist = hist_id_nil;
    te->dragging = false;
    chrome_workspace_set_text_edit(false);

    const struct map *m = session_map();
    const struct map_text *cur = m ? map_text_get_c(m, id) : nullptr;
    const struct map_layer *lyr = cur ? map_layer_c(m, cur->layer_id, nullptr) : nullptr;
    if (cur && lyr && !lyr->locked) {
        if (is_new && strbuf_empty(&te->buf)) {
            if (add_hist != hist_id_nil && session_hist() &&
                hist_current(session_hist()) == add_hist)
            {
                session_undo();
            }
            else {
                (void) session_del_entities(&id, 1);
            }
        }
        else if (!str_eq(strbuf_str(&te->buf), strbuf_str(&te->orig))) {
            struct map_text next = map_text_clone(cur);
            strbuf_set(&next.text, strbuf_str(&te->buf));
            next.cached_dim = (typeof(next.cached_dim)) {0};
            (void) session_set_texts_props(
                    &id, 1, &next, str_lit("Edit Text"), 0);
            map_text_free(&next);
            session_coalesce_break();
        }
    }

    text_edit_notify_tool();
    editor_render_invalidate();
    engine_redraw();
}

void editor_text_edit_cancel_if_missing(void)
{
    struct editor_text_edit *te = text_edit_get();
    if (!te || !te->active) return;

    const struct map *m = session_map();
    const struct map_text *cur = m ? map_text_get_c(m, te->entity_id) : nullptr;
    if (cur && editor_entity_unlocked(m, te->entity_id)) return;

    te->active = false;
    te->entity_id = map_id_nil;
    te->is_new = false;
    te->add_hist = hist_id_nil;
    te->dragging = false;
    chrome_workspace_set_text_edit(false);
    text_edit_notify_tool();
    engine_redraw();
}

static size_t text_edit_clamp_utf8(const struct strbuf *buf, size_t pos)
{
    pos = locus_min(pos, buf->len);
    while (pos > 0 && pos < buf->len && ((uint8_t) buf->str[pos] & 0xC0U) == 0x80U)
        pos--;
    return pos;
}

void editor_text_edit_sync_from_panel(map_id entity_id, struct str text)
{
    struct editor_text_edit *te = text_edit_get();
    if (!te || !te->active || te->entity_id != entity_id) return;

    strbuf_set(&te->buf, text);
    strbuf_set(&te->orig, text);
    te->caret = text_edit_clamp_utf8(&te->buf, te->caret);
    te->anchor = text_edit_clamp_utf8(&te->buf, te->anchor);
    engine_redraw();
}


// -----------------------------------------------------------------------------
// input events
// -----------------------------------------------------------------------------

static bool text_edit_ctrl_key(struct editor_text_edit *te, const struct ev_key *ev)
{
    if (!ev_mods_has(ev->mods, ev_mods_ctrl)) return false;

    switch (ev->c)
    {
    case 'a': {
        ev_consume_key(ev);
        te->anchor = 0;
        te->caret = te->buf.len;
        return true;
    }
    case 'c': {
        ev_consume_key(ev);
        size_t lo = 0, hi = 0;
        text_edit_sel_range(te, &lo, &hi);
        if (lo < hi) ui_clipboard_copy(te->buf.str + lo, hi - lo);
        else ui_clipboard_copy(strbuf_cstr(&te->buf), te->buf.len);
        return true;
    }
    case 'x': {
        ev_consume_key(ev);
        size_t lo = 0, hi = 0;
        text_edit_sel_range(te, &lo, &hi);
        if (lo < hi) {
            ui_clipboard_copy(te->buf.str + lo, hi - lo);
            (void) text_edit_delete_sel(te);
        }
        else {
            ui_clipboard_copy(strbuf_cstr(&te->buf), te->buf.len);
            strbuf_clear(&te->buf);
            te->caret = 0;
            te->anchor = 0;
        }
        te->blink_t0 = sys_now();
        return true;
    }
    case 'v': {
        ev_consume_key(ev);
        (void) text_edit_insert_str(te, ui_clipboard_get());
        return true;
    }
    default: { return false; }
    }
}

static void text_edit_move_hori(struct editor_text_edit *te, int dir, bool shift)
{
    size_t lo = 0, hi = 0;
    text_edit_sel_range(te, &lo, &hi);
    if (!shift && lo < hi) {
        te->caret = (dir < 0) ? lo : hi;
        te->anchor = te->caret;
        return;
    }
    struct str s = strbuf_str(&te->buf);
    te->caret = (dir < 0) ? str_utf8_prev(s, te->caret) : str_utf8_next(s, te->caret);
    if (!shift) te->anchor = te->caret;
}

static void text_edit_move_vert(
        struct editor_text_edit *te, const struct map_text *txt, int dir, bool shift)
{
    double ppc = editor_px_per_cell();
    if (!f64_is_pos(ppc)) return;

    struct font_spec spec = editor_text_font_spec(txt, ppc);
    struct font_metrics fm = font_metrics(spec);
    struct str s = strbuf_str(&te->buf);
    enum font_align align = (enum font_align) txt->font.align;

    struct pos cur = font_cursor_aligned(spec, s, te->caret, align);
    unit ty = (dir < 0)
        ? (cur.y - fm.line_h / 2)
        : (cur.y + fm.line_h + fm.line_h / 2);

    te->caret = (ty < 0)
        ? 0
        : font_hit_test_aligned(spec, s, make_pos(cur.x, ty), align);
    if (!shift) te->anchor = te->caret;
}

static void text_edit_move_line(struct editor_text_edit *te, bool to_end, bool shift)
{
    if (!to_end) {
        while (te->caret > 0 && te->buf.str[te->caret - 1] != '\n')
            te->caret--;
    }
    else {
        while (te->caret < te->buf.len && te->buf.str[te->caret] != '\n')
            te->caret++;
    }
    if (!shift) te->anchor = te->caret;
}

static bool text_edit_handle_key(
        struct editor_text_edit *te, const struct map_text *txt,
        const struct ev_key *ev, bool *out_done)
{
    if (ev->c >= ' ' && ev->c <= '~') {
        if (ev_mods_has(ev->mods, ev_mods_ctrl))
            return text_edit_ctrl_key(te, ev);
        ev_consume_key(ev);
        return false;
    }

    bool shift = ev_mods_has(ev->mods, ev_mods_shift);
    switch (ev->c)
    {
    case ev_key_escape: {
        ev_consume_key(ev);
        *out_done = true;
        return false;
    }
    case ev_key_return: {
        ev_consume_key(ev);
        if (ev_mods_has(ev->mods, ev_mods_ctrl)) {
            *out_done = true;
            return false;
        }
        return text_edit_insert_cp(te, '\n');
    }
    case ev_key_backspace: {
        ev_consume_key(ev);
        if (text_edit_delete_sel(te)) return true;
        if (!te->caret) return false;
        size_t prev = str_utf8_prev(strbuf_str(&te->buf), te->caret);
        strbuf_erase(&te->buf, prev, te->caret - prev);
        te->caret = prev;
        te->anchor = prev;
        return true;
    }
    case ev_key_delete: {
        ev_consume_key(ev);
        if (text_edit_delete_sel(te)) return true;
        if (te->caret >= te->buf.len) return false;
        size_t next = str_utf8_next(strbuf_str(&te->buf), te->caret);
        strbuf_erase(&te->buf, te->caret, next - te->caret);
        te->anchor = te->caret;
        return true;
    }
    case ev_key_left:  { ev_consume_key(ev); text_edit_move_hori(te, -1, shift); return false; }
    case ev_key_right: { ev_consume_key(ev); text_edit_move_hori(te,  1, shift); return false; }
    case ev_key_up:    { ev_consume_key(ev); text_edit_move_vert(te, txt, -1, shift); return false; }
    case ev_key_down:  { ev_consume_key(ev); text_edit_move_vert(te, txt,  1, shift); return false; }
    case ev_key_home:  { ev_consume_key(ev); text_edit_move_line(te, false, shift); return false; }
    case ev_key_end:   { ev_consume_key(ev); text_edit_move_line(te, true,  shift); return false; }
    default:           { return false; }
    }
}

static void text_edit_handle_mouse(
        struct editor_text_edit *te, const struct map_text *txt,
        struct rect area, double ppc)
{
    struct pos mp = ev_mouse_pos();
    bool can_click = !ui_capture_any() && !chrome_point_occluded(mp) && rect_contains(area, mp);

    if (te->dragging) {
        struct pt wp = editor_screen_to_world(mp);
        te->caret = text_edit_hit_caret(te, txt, wp, ppc);
        te->blink_t0 = sys_now();
        engine_redraw();
        if (editor_left_released()) te->dragging = false;
        return;
    }

    if (!can_click) return;

    ev_foreach_button(ev) {
        if (ev->button != ev_button_left || ev->state != ev_state_down) continue;
        ev_consume_button(ev);

        struct pt wp = editor_screen_to_world(mp);
        if (!text_edit_box_contains(te, txt, wp, ppc)) {
            editor_text_edit_commit();
            return;
        }

        ui_focus_reset();
        size_t pos = text_edit_hit_caret(te, txt, wp, ppc);
        te->caret = pos;
        if (!ev_mods_has(ev->mods, ev_mods_shift)) te->anchor = pos;
        te->dragging = true;
        te->blink_t0 = sys_now();
        engine_redraw();
        return;
    }
}

void editor_text_edit_event(struct rect area)
{
    struct editor_text_edit *te = text_edit_get();
    if (!te || !te->active) return;

    const struct map *m = session_map();
    const struct map_text *txt = m ? map_text_get_c(m, te->entity_id) : nullptr;
    if (!txt || !editor_entity_unlocked(m, te->entity_id)) {
        editor_text_edit_cancel_if_missing();
        return;
    }

    bool mutated = false;
    bool moved = false;
    bool done = false;

    ev_foreach_key(ev) {
        if (ev->state == ev_state_up) continue;
        size_t prev_caret = te->caret, prev_anchor = te->anchor;
        mutated |= text_edit_handle_key(te, txt, ev, &done);
        if (te->caret != prev_caret || te->anchor != prev_anchor) moved = true;
        if (done) {
            editor_text_edit_commit();
            return;
        }
    }

    ev_foreach_text(ev) {
        ev_consume_text(ev);
        mutated |= text_edit_insert_cp(te, ev->codepoint);
    }

    if (mutated) text_edit_notify_tool();
    if (mutated || moved) {
        te->blink_t0 = sys_now();
        engine_redraw();
    }

    text_edit_handle_mouse(te, txt, area, editor_px_per_cell());
}


// -----------------------------------------------------------------------------
// rendering
// -----------------------------------------------------------------------------

struct text_edit_rc {
    struct font_spec spec;
    struct dim box_px;
    struct pt sp;
    struct str s;
    enum font_align align;
    double angle;
    double ca;
    double sa;
};

static struct pt text_edit_local_to_screen(
        const struct text_edit_rc *trc, double lx, double ly)
{
    double rx = lx - 0.5 * (double) trc->box_px.w;
    double ry = ly - 0.5 * (double) trc->box_px.h;
    return pt_add(trc->sp, pt_rot(make_pt(rx, ry), trc->ca, trc->sa));
}

static void text_edit_render_selection(
        render_layer layer, const struct text_edit_rc *trc, size_t lo, size_t hi)
{
    if (lo >= hi || !trc->s.len) return;
    struct font_metrics fm = font_metrics(trc->spec);
    size_t line_start = 0;

    while (line_start <= trc->s.len) {
        const char *nl = (line_start < trc->s.len)
            ? memchr(trc->s.str + line_start, '\n', trc->s.len - line_start) : nullptr;
        size_t line_end = nl ? (size_t) (nl - trc->s.str) : trc->s.len;

        if (hi > line_start && lo <= line_end) {
            size_t seg_lo = locus_max(lo, line_start);
            size_t seg_hi = locus_min(hi, line_end);
            struct pos p0 = font_cursor_aligned(trc->spec, trc->s, seg_lo, trc->align);
            struct pos p1 = font_cursor_aligned(trc->spec, trc->s, seg_hi, trc->align);
            unit x1 = p1.x;
            if (hi > line_end && x1 == p0.x)
                x1 += locus_max(fm.space_w, (unit) 4);

            unit w_px = locus_max(x1 - p0.x, (unit) 1);
            unit h_px = locus_max(fm.line_h, (unit) 1);
            struct pt c = text_edit_local_to_screen(
                    trc,
                    0.5 * ((double) p0.x + (double) x1),
                    (double) p0.y + 0.5 * (double) h_px);
            struct rect r = make_rect(
                    editor_clamp_screen_px(c.x - 0.5 * (double) w_px),
                    editor_clamp_screen_px(c.y - 0.5 * (double) h_px),
                    w_px, h_px);
            render_rect(layer, r, (struct render_rect_opts) {
                .fill = editor_st.text.select,
                .angle = (float) trc->angle,
            });
        }

        if (!nl) break;
        line_start = line_end + 1U;
    }
}

static void text_edit_render_caret(
        render_layer layer, const struct text_edit_rc *trc,
        size_t caret, sys_ts blink_t0)
{
    sys_ts blink = editor_st.text.blink;
    if (blink > 0) {
        sys_ts now = sys_now();
        sys_ts dt = (now >= blink_t0) ? (now - blink_t0) : 0;
        sys_ts phase = dt / blink;
        engine_wake_at(blink_t0 + (phase + 1) * blink);
        if ((phase % 2) != 0) return;
    }

    struct font_metrics fm = font_metrics(trc->spec);
    struct pos cp = font_cursor_aligned(trc->spec, trc->s, caret, trc->align);
    struct pt p_top = text_edit_local_to_screen(trc, (double) cp.x, (double) cp.y);
    struct pt p_bot = text_edit_local_to_screen(
            trc, (double) cp.x, (double) (cp.y + fm.line_h));

    render_line(layer, (struct line) {
        make_pos(editor_clamp_screen_px(p_top.x), editor_clamp_screen_px(p_top.y)),
        make_pos(editor_clamp_screen_px(p_bot.x), editor_clamp_screen_px(p_bot.y)),
    }, (struct render_line_opts) {
        .a_fg = editor_st.text.caret.color,
        .width = editor_st.text.caret.width,
        .cap = render_cap_butt,
    });
}

void editor_text_edit_render(render_layer base, struct rect area)
{
    const struct editor_text_edit *te = text_edit_get();
    const struct map *m = session_map();
    if (!te || !te->active || !m) return;

    const struct map_text *txt = map_text_get_c(m, te->entity_id);
    if (!txt || !f64_is_pos(txt->font.size)) return;

    double ppc = editor_px_per_cell();
    if (!f64_is_pos(ppc)) return;

    double world_w = 0.0, world_h = 0.0;
    editor_text_measure_world(txt, strbuf_str(&te->buf), &world_w, &world_h);
    double pad2 = txt->box.enabled ? (2.0 * txt->box.padding * txt->font.size) : 0.0;
    double box_w = world_w + pad2;
    double box_h = world_h + pad2;

    struct editor_render_ctx rc = editor_preview_render_ctx(base);
    struct rect box_dst = editor_ctx_quad_rect(&rc, txt->pos, box_w, box_h);
    struct rect edit_dst = editor_ctx_quad_rect(
            &rc, txt->pos, fmax(box_w, 0.5 * txt->font.size), fmax(box_h, txt->font.size));

    struct str s = strbuf_str(&te->buf);
    struct font_spec spec = editor_text_font_spec(txt, ppc);
    struct text_edit_rc trc = {
        .spec = spec,
        .box_px = font_measure(spec, s),
        .sp = session_world_to_screen_pt(txt->pos),
        .s = s,
        .align = (enum font_align) txt->font.align,
        .angle = txt->angle,
        .ca = cos(txt->angle),
        .sa = sin(txt->angle),
    };
    struct pos spos = make_pos(
            editor_clamp_screen_px(trc.sp.x), editor_clamp_screen_px(trc.sp.y));

    render_clip_push(area);

    if (txt->box.enabled) {
        render_rect(base, box_dst, (struct render_rect_opts) {
            .fill = txt->box.fill,
            .stroke = txt->box.border,
            .stroke_width = (float) (txt->box.border_w * ppc),
            .radius = (float) (txt->box.radius * ppc),
            .angle = (float) txt->angle,
        });
    }

    size_t lo = 0, hi = 0;
    text_edit_sel_range(te, &lo, &hi);
    text_edit_render_selection(base + 1, &trc, lo, hi);

    render_rect(base + 1, edit_dst, (struct render_rect_opts) {
        .stroke = editor_st.text.edit_frame.color,
        .stroke_width = editor_st.text.edit_frame.width,
        .angle = (float) txt->angle,
    });

    if (s.len > 0) {
        float halo_w = txt->halo.enabled
            ? (float) (txt->halo.width * txt->font.size * ppc) : 0.0f;
        render_text(base + 2, spec, spos, s, (struct render_text_opts) {
            .fg = txt->color,
            .halo = txt->halo.enabled ? txt->halo.color : rgba_nil(),
            .halo_width = halo_w,
            .angle = (float) txt->angle,
            .align = trc.align,
            .centered = true,
        });
    }

    text_edit_render_caret(base + 3, &trc, te->caret, te->blink_t0);

    render_clip_pop();
}
