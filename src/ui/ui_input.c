/* ui_input.c
   Rémi Attab (remi.attab@gmail.com), 24 Jun 2021
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// style
// -----------------------------------------------------------------------------

void ui_input_style_default(struct ui_style *s)
{
    s->input.base = (struct ui_input_style) {
        .pad = make_dim(2, 2),
        .font = font_base,
        .fg = s->rgba.fg,
        .bg = s->rgba.bg,
        .border = s->rgba.box.border,
        .carret = { .fg = s->rgba.carret, .blink = s->carret.blink },
    };

    s->input.line = s->input.base;
    s->input.line.pad.h = 0;
}


// -----------------------------------------------------------------------------
// input
// -----------------------------------------------------------------------------

struct ui_input ui_input_new_s(
        struct ui_panel *panel, const struct ui_input_style *s, size_t len)
{
    struct ui_input input = {
        .w = make_ui_widget(engine_dim_margin(len, 1, s->pad)),
        .s = *s,
        .panel = panel,
        .view = { .col = 0, .len = len },
    };

    strbuf_init(&input.buf, len + 1);
    return input;
}

struct ui_input ui_input_new(struct ui_panel *panel, size_t len)
{
    return ui_input_new_s(panel, &ui_st.input.base, len);
}

void ui_input_free(struct ui_input *input)
{
    ui_focus_forget(input);
    strbuf_free(&input->buf);
    *input = (struct ui_input) {0};
}

void ui_input_focus(struct ui_input *input)
{
    ui_focus_acquire(input->panel, input);
}

static void ui_input_view_update(struct ui_input *input)
{
    if (input->carret < input->view.col)
        input->view.col = input->carret;

    if (input->view.len && input->carret >= input->view.col + input->view.len)
        input->view.col = (input->carret - input->view.len) + 1;
}

void ui_input_clear(struct ui_input *input)
{
    strbuf_clear(&input->buf);
    input->carret = 0;
    ui_input_view_update(input);
}

void ui_input_set(struct ui_input *input, const char *str)
{
    strbuf_set_cstr(&input->buf, str);
    input->carret = 0;
    ui_input_view_update(input);
}

size_t ui_input_get_str(struct ui_input *input, const char **str)
{
    struct str s = str_trim_left(strbuf_str(&input->buf));
    *str = s.str;
    return s.len;
}

bool ui_input_get_u64(struct ui_input *input, uint64_t *ret)
{
    return str_parse_u64(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_hex(struct ui_input *input, uint64_t *ret)
{
    return str_parse_hex(str_trim(strbuf_str(&input->buf)), ret);
}

bool ui_input_get_symbol(struct ui_input *input, struct symbol *ret)
{
    if (!input->buf.len) return false;
    return symbol_parse(input->buf.str, input->buf.len, ret) >= 0;
}

void ui_input_render(struct ui_input *input, struct ui_layout *layout)
{
    ui_layout_add(layout, &input->w);

    const render_layer layer_bg = render_layer_push(3);
    const render_layer layer_fg = layer_bg + 1;
    const render_layer layer_cursor = layer_bg + 2;

    render_rect_fill(layer_bg, input->s.bg, input->w);
    render_rect_line(layer_fg, input->s.border, input->w);

    struct pos pos = {
        .x = input->w.x + input->s.pad.w,
        .y = input->w.y + input->s.pad.h,
    };

    assert(input->view.col <= input->buf.len);
    struct str view = str_sub(strbuf_str(&input->buf), input->view.col, input->view.len);
    if (view.len)
        render_font(layer_fg, input->s.font, input->s.fg, pos, view.str, view.len);

    do {
        if (ui_focus_element() != input) break;
        if (((sys_now() / input->s.carret.blink) % 2) == 0) break;

        struct dim cell = engine_cell();
        struct rect carret = {
            .x = pos.x + (input->carret - input->view.col) * cell.w,
            .y = pos.y,
            .w = cell.w,
            .h = cell.h
        };
        render_rect_fill(layer_cursor, input->s.carret.fg, carret);
    } while (false);

    render_layer_pop();
}

// -----------------------------------------------------------------------------
// event
// -----------------------------------------------------------------------------

static bool ui_input_event_click(struct ui_input *input)
{
    struct pos cursor = ev_mouse_pos();
    if (!rect_contains(input->w, cursor)) {
        if (ui_focus_element() == input)
            ui_focus_release(input->panel, input);
        return false;
    }
    ui_focus_acquire(input->panel, input);

    size_t col = (size_t) ((cursor.x - input->w.x) / engine_cell().w) + input->view.col;
    input->carret = locus_min(col, input->buf.len);

    return true;
}

static void ui_input_event_move(struct ui_input *input, int hori)
{
    if (hori > 0)
        input->carret = locus_min(input->carret + 1, input->buf.len);

    if (hori < 0 && input->carret > 0)
        input->carret--;

    ui_input_view_update(input);
}

static void ui_input_event_ins(struct ui_input *input, char key, enum ev_mods mods)
{
    assert(key != '\n');
    if (mods == ev_mods_shift) key = str_keycode_shift(key);

    strbuf_insert_char(&input->buf, input->carret, key);
    input->carret++;
    ui_input_view_update(input);
}

static void ui_input_event_copy(struct ui_input *input)
{
    ui_clipboard_copy(strbuf_cstr(&input->buf), input->buf.len);
}

static void ui_input_event_paste(struct ui_input *input)
{
    strbuf_set(&input->buf, make_str(ui_clipboard_str(), ui_clipboard_len()));
    input->carret = input->buf.len;
    ui_input_view_update(input);
}

static void ui_input_event_delete(struct ui_input *input)
{
    if (input->carret >= input->buf.len) return;
    strbuf_erase(&input->buf, input->carret, 1);
}

static void ui_input_event_backspace(struct ui_input *input)
{
    if (!input->carret) return;
    input->carret--;
    strbuf_erase(&input->buf, input->carret, 1);
    ui_input_view_update(input);
}


bool ui_input_event(struct ui_input *input)
{
    bool ret = false;

    for (auto ev = ev_next_button(nullptr); ev; ev = ev_next_button(ev)) {
        if (ev->button != ev_button_left) continue;
        if (ev->state != ev_state_up) continue;

        if (ui_input_event_click(input))
            ev_consume_button(ev);
    }

    for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev)) {
        if (ui_focus_element() != input) continue;
        if (ev->state == ev_state_up) continue;

        switch (ev->c)
        {
        case ev_key_return: { ev_consume_key(ev); ret = true; break; }

        case ev_key_left: { ev_consume_key(ev); ui_input_event_move(input, -1); break; }
        case ev_key_right: { ev_consume_key(ev); ui_input_event_move(input, 1); break; }

        case ' '...'~': { // from 32 to 176 on the ascii table.
            if (ev_mods_allows(ev->mods, ev_mods_shift)) {
                ev_consume_key(ev);
                ui_input_event_ins(input, ev->c, ev->mods);
            }
            else if (ev->mods == ev_mods_ctrl) {
                switch (ev->c)
                {
                case 'c': { ev_consume_key(ev); ui_input_event_copy(input); break; }
                case 'v': { ev_consume_key(ev); ui_input_event_paste(input); break; }
                default: { break; }
                }
            }
            break;
        }

        case ev_key_delete: { ev_consume_key(ev); ui_input_event_delete(input); break; }
        case ev_key_backspace: { ev_consume_key(ev); ui_input_event_backspace(input); break; }

        case ev_key_up:
        case ev_key_home: {
            ev_consume_key(ev);
            input->carret = 0;
            ui_input_view_update(input);
            break;
        }

        case ev_key_down:
        case ev_key_end: {
            ev_consume_key(ev);
            input->carret = input->buf.len;
            ui_input_view_update(input);
            break;
        }

        default: { break; }
        }
    }

    return ret;
}

bool ui_input_cycle(struct ui_input *const *inputs, size_t len)
{
    if (!len) return false;

    void *active = ui_focus_element();
    size_t ix = len;
    for (size_t i = 0; i < len; ++i) {
        if (inputs[i] == active) {
            ix = i;
            break;
        }
    }

    if (ix == len && (!inputs[0]->panel || ui_focus_panel() != inputs[0]->panel))
        return false;

    bool ret = false;
    for (auto ev = ev_next_key(nullptr); ev; ev = ev_next_key(ev)) {
        if (ev->state == ev_state_up) continue;
        if (ev->c != ev_key_tab) continue;
        if (!ev_mods_allows(ev->mods, ev_mods_shift)) continue;

        bool back = ev_mods_has(ev->mods, ev_mods_shift);
        size_t next = 0;
        if (ix < len) next = back ? (ix + len - 1) % len : (ix + 1) % len;
        else next = back ? len - 1 : 0;

        ix = next;
        ui_input_focus(inputs[next]);
        ev_consume_key(ev);
        ret = true;
    }

    return ret;
}
