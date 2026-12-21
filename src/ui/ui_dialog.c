/* ui_dialog.c
   Rémi Attab (remi.attab@gmail.com), 10 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// helpers
// -----------------------------------------------------------------------------

static struct ui_dialog *ui_dialog_preset(
        const char *title, const char *message,
        struct ui_dialog_btn b0, struct ui_dialog_btn b1)
{
    return ui_dialog_alloc_opts((struct ui_dialog_opts) {
        .title = title,
        .message = message,
        .size = ui_st.dialog.confirm_size,
        .btns = { b0, b1 },
        .closable = true,
    });
}


// -----------------------------------------------------------------------------
// modal ops
// -----------------------------------------------------------------------------

static void ui_dialog_modal_event(struct ui_modal *m)
{
    struct ui_dialog *d = (struct ui_dialog *) m;

    for (size_t i = 0; i < d->btns.len; ++i) {
        if (ui_button_event(&d->btns.v[i].btn)) {
            d->result = d->btns.v[i].res;
            ui_modal_close(&d->modal);
            return;
        }
    }
    
    for (size_t i = 0; i < d->btns.len; ++i) {
        if (!d->btns.v[i].submit) continue;
        if (ui_widget_active(&d->btns.v[i].btn.w) && ev_key_press(ev_key_return, ev_mods_nil)) {
            d->result = d->btns.v[i].res;
            ui_modal_close(&d->modal);
            return;
        }
    }
}

static void ui_dialog_modal_dismiss(struct ui_modal *m)
{
    struct ui_dialog *d = (struct ui_dialog *) m;
    d->result = ui_dialog_cancel;
}

static const struct ui_modal_ops ui_dialog_modal_ops = {
    .event = ui_dialog_modal_event,
    .dismiss = ui_dialog_modal_dismiss,
};


// -----------------------------------------------------------------------------
// dialog
// -----------------------------------------------------------------------------

struct ui_dialog *ui_dialog_alloc_opts(struct ui_dialog_opts opts)
{
    struct ui_dialog *d = mem_alloc_t(d);
    *d = (struct ui_dialog) {
        .modal = ui_modal(
                .title = opts.title,
                .id = opts.id,
                .size = opts.size,
                .closable = opts.closable,
                .ops = &ui_dialog_modal_ops),
        .s = opts.style ? opts.style : &ui_st.dialog,
    };

    if (opts.message && opts.message[0] != '\0')
        d->msg = ui_label(.text = opts.message, .id = "message");

    if (!opts.btns[0].text)
        opts.btns[0] = ui_dialog_btn_ok("OK");

    for (size_t i = 0; i < ui_dialog_btn_cap && opts.btns[i].text; ++i) {
        const struct ui_dialog_btn *spec = &opts.btns[i];
        assert(spec->res != ui_dialog_none);
        d->btns.v[d->btns.len++] = (typeof(d->btns.v[0])) {
            .btn = ui_button(
                    .text = spec->text,
                    .variant = spec->variant,
                    .id = spec->id),
            .res = spec->res,
            .submit = spec->submit,
        };
    }

    ui_layout_build(ui_modal_panel(&d->modal)) {
        ui_col(.w = ui_grow(1), .h = ui_grow(1), .gap = d->s->body_gap) {
            if (!ui_str_empty(&d->msg.str))
                ui_item(&d->msg, .w = ui_grow(1));
            ui_spacer();
            ui_row(.w = ui_grow(1), .gap = d->s->btn_gap, .align = ui_align_center) {
                ui_spacer();
                for (size_t i = 0; i < d->btns.len; ++i)
                    ui_item(&d->btns.v[i].btn);
            }
        }
    }
    return d;
}

struct ui_dialog *ui_dialog_alloc_confirm(
        const char *title, const char *message, const char *ok_text)
{
    const char *label = (ok_text && ok_text[0] != '\0') ? ok_text : "Confirm";
    return ui_dialog_preset(
            title, message, ui_dialog_btn_cancel(nullptr), ui_dialog_btn_ok(label));
}

struct ui_dialog *ui_dialog_alloc_danger(
        const char *title, const char *message, const char *ok_text)
{
    return ui_dialog_preset(
            title, message, ui_dialog_btn_cancel(nullptr), ui_dialog_btn_danger(ok_text));
}

struct ui_dialog *ui_dialog_alloc_alert(const char *title, const char *message)
{
    return ui_dialog_preset(
            title, message, ui_dialog_btn_ok("OK"), (struct ui_dialog_btn) {0});
}

void ui_dialog_free(struct ui_dialog *d)
{
    if (!d) return;
    ui_dialog_close(d);

    if (d->modal.panel)
        ui_layout_tree_clear(&d->modal.panel->layout);
    ui_modal_free(&d->modal);

    ui_label_free(&d->msg);
    for (size_t i = 0; i < d->btns.len; ++i)
        ui_button_free(&d->btns.v[i].btn);
    mem_free(d);
}

void ui_dialog_open(struct ui_dialog *d)
{
    assert(d);
    if (ui_modal_is_open(&d->modal)) return;

    d->result = ui_dialog_none;
    (void) ui_modal_open(&d->modal);
}

void ui_dialog_close(struct ui_dialog *d)
{
    assert(d);
    ui_modal_close(&d->modal);
}

bool ui_dialog_is_open(const struct ui_dialog *d)
{
    assert(d);
    return ui_modal_is_open(&d->modal);
}

enum ui_dialog_res ui_dialog_event(struct ui_dialog *d)
{
    assert(d);
    enum ui_dialog_res res = d->result;
    d->result = ui_dialog_none;
    return res;
}

struct ui_panel *ui_dialog_panel(struct ui_dialog *d)
{
    assert(d);
    return ui_modal_panel(&d->modal);
}

struct ui_layout_tree *ui_dialog_layout(struct ui_dialog *d)
{
    assert(d);
    return ui_modal_layout(&d->modal);
}

struct rect ui_dialog_rect(const struct ui_dialog *d)
{
    assert(d);
    return ui_modal_rect(&d->modal);
}

struct rect ui_dialog_btn_rect(const struct ui_dialog *d, enum ui_dialog_res res)
{
    assert(d);
    if (!ui_modal_is_open(&d->modal) || res == ui_dialog_none) return rect_nil();
    for (size_t i = 0; i < d->btns.len; ++i) {
        if (d->btns.v[i].res == res)
            return ui_widget_visible_rect(&d->btns.v[i].btn.w);
    }
    return rect_nil();
}
