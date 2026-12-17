/* ux_grid_form_event.c
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// mode switching & input helpers
// -----------------------------------------------------------------------------

static void ux_grid_swap_inputs(struct ui_input *a, struct ui_input *b)
{
    locus_cleanup(strbuf_free) struct strbuf tmp = strbuf_clone(&a->buf);
    ui_input_set_end_str(a, strbuf_str(&b->buf));
    ui_input_set_end_str(b, strbuf_str(&tmp));
}

static uint32_t ux_grid_form_poll_plain(struct ui_input *in)
{
    enum ui_input_ev iev = ui_input_poll(in);
    uint32_t ev = ux_grid_ev_none;
    if (iev & ui_input_ev_changed)   ev |= ux_grid_ev_changed;
    if (iev & ui_input_ev_submitted) ev |= ux_grid_ev_submitted;
    return ev;
}

static uint32_t ux_grid_form_poll_input(
        struct ui_input *in, uint32_t ev_field, uint32_t ev_blur)
{
    enum ui_input_ev iev = ui_input_poll(in);
    uint32_t ev = ux_grid_ev_none;
    if (iev & ui_input_ev_changed)
        ev |= ux_grid_ev_changed | ev_field;
    if (iev & ui_input_ev_submitted)
        ev |= ux_grid_ev_changed | ev_field | ux_grid_ev_submitted | ux_grid_ev_break_coal | ev_blur;
    if (iev & (ui_input_ev_blurred | ui_input_ev_cancelled))
        ev |= ux_grid_ev_break_coal | ev_blur;
    return ev;
}

static void ux_grid_form_switch_mode(
        struct ux_grid_form *f, enum map_size_mode next)
{
    if (f->mode == next) {
        ux_grid_form_sync_mode_ui(f);
        return;
    }

    if (next == map_size_grid) {
        ux_grid_form_read_paper_inputs(f);
        double cin = map_grid_default_cell_in;
        (void) ux_grid_form_get_cell_in(f, &cin);
        uint32_t w = 0, h = 0;
        if (map_paper_fit_cells(f->paper_w_in, f->paper_h_in, f->margin_in, cin, &w, &h)) {
            ui_input_setf(&f->ui.w, "%u", w);
            ui_input_setf(&f->ui.h, "%u", h);
        }
    }
    else {
        uint64_t w = 0, h = 0;
        double cin = map_grid_default_cell_in;
        if (!ux_grid_form_get_cell_in(f, &cin)) {
            cin = map_grid_default_cell_in;
            ux_grid_form_set_cell_in(f, cin);
        }
        if (ui_input_get_u64(&f->ui.w, &w) && w >= 1 && w <= map_grid_max_dim &&
            ui_input_get_u64(&f->ui.h, &h) && h >= 1 && h <= map_grid_max_dim)
        {
            f->paper_w_in = (double) w * cin;
            f->paper_h_in = (double) h * cin;
            f->margin_in = 0.0;
            (void) ui_dropdown_select(&f->ui.paper, ux_grid_paper_id_custom);
            ux_grid_form_write_paper_inputs(f);
        }
    }

    f->mode = next;
    ux_grid_form_sync_mode_ui(f);
}


// -----------------------------------------------------------------------------
// sizing & grid events
// -----------------------------------------------------------------------------

static uint32_t ux_grid_form_event_print(struct ux_grid_form *f)
{
    uint32_t ev = ux_grid_ev_none;

    if (ui_dropdown_event(&f->ui.paper)) {
        ux_grid_form_read_paper_inputs(f);
        enum map_paper_id pid = ux_grid_selected_paper(f);
        const struct map_paper *p = map_paper_get(pid);
        if (p) {
            double cin = map_grid_default_cell_in;
            bool had_cin = ux_grid_form_get_cell_in(f, &cin);
            bool unit_changed = (f->paper_unit != p->unit);
            f->paper_unit = p->unit;
            f->paper_w_in = p->w_in;
            f->paper_h_in = p->h_in;
            (void) ui_dropdown_select(&f->ui.paper_unit, (uint64_t) p->unit + 1U);
            ux_grid_form_write_paper_inputs(f);
            if (unit_changed) {
                ux_grid_form_sync_unit_ui(f);
                if (had_cin) ux_grid_form_set_cell_in(f, cin);
            }
        }
        ev |= ux_grid_ev_changed;
    }

    if (ui_dropdown_event(&f->ui.paper_unit)) {
        ux_grid_form_read_paper_inputs(f);
        double cin = map_grid_default_cell_in;
        bool had_cin = ux_grid_form_get_cell_in(f, &cin);
        uint64_t uid = ui_dropdown_selected(&f->ui.paper_unit);
        enum map_paper_unit next = (uid > 0 && uid <= map_paper_unit_len)
            ? (enum map_paper_unit) (uid - 1U) : map_paper_in;
        if (next != f->paper_unit) {
            f->paper_unit = next;
            ux_grid_form_sync_unit_ui(f);
            ux_grid_form_write_paper_inputs(f);
            if (had_cin) ux_grid_form_set_cell_in(f, cin);
            ev |= ux_grid_ev_changed;
        }
    }

    if (ui_button_event(&f->ui.paper_swap)) {
        ux_grid_form_read_paper_inputs(f);
        f->paper_h_in = locus_xchg(&f->paper_w_in, f->paper_h_in);
        ux_grid_swap_inputs(&f->ui.paper_w, &f->ui.paper_h);
        ev |= ux_grid_ev_changed;
    }

    ev |= ux_grid_form_poll_plain(&f->ui.paper_w);
    ev |= ux_grid_form_poll_plain(&f->ui.paper_h);
    ev |= ux_grid_form_poll_plain(&f->ui.margin);

    double pw = 0.0, ph = 0.0;
    if (ui_input_get_f64(&f->ui.paper_w, &pw) && f64_is_pos(pw) &&
        ui_input_get_f64(&f->ui.paper_h, &ph) && f64_is_pos(ph))
    {
        double pw_in = ux_grid_unit_to_in(pw, f->paper_unit);
        double ph_in = ux_grid_unit_to_in(ph, f->paper_unit);
        enum map_paper_id pid = ux_grid_selected_paper(f);
        if (pid != map_paper_custom && !ux_grid_paper_matches(pid, pw_in, ph_in)) {
            f->paper_w_in = pw_in;
            f->paper_h_in = ph_in;
            (void) ui_dropdown_select(&f->ui.paper, ux_grid_paper_id_custom);
        }
    }
    return ev;
}

static uint32_t ux_grid_form_event_sizing(struct ux_grid_form *f)
{
    uint32_t ev = ux_grid_ev_none;

    if (ui_button_event(&f->ui.mode_grid)) {
        ux_grid_form_switch_mode(f, map_size_grid);
        ev |= ux_grid_ev_changed;
    }
    if (ui_button_event(&f->ui.mode_print)) {
        ux_grid_form_switch_mode(f, map_size_print);
        ev |= ux_grid_ev_changed;
    }

    if (f->mode == map_size_grid) {
        if (ui_button_event(&f->ui.swap)) {
            ux_grid_swap_inputs(&f->ui.w, &f->ui.h);
            ev |= ux_grid_ev_changed;
        }
        ev |= ux_grid_form_poll_plain(&f->ui.w);
        ev |= ux_grid_form_poll_plain(&f->ui.h);
        return ev;
    }

    return ev | ux_grid_form_event_print(f);
}

static bool ux_grid_form_event_cell_chips(struct ux_grid_form *f)
{
    bool chip = false;
    if (ui_button_event(&f->ui.cell_in_1)) {
        ui_input_set_end(&f->ui.cell_in, (f->paper_unit == map_paper_mm) ? "25" : "1");
        chip = true;
    }
    if (ui_button_event(&f->ui.cell_in_half)) {
        ui_input_set_end(&f->ui.cell_in, (f->paper_unit == map_paper_mm) ? "12.5" : "0.5");
        chip = true;
    }
    if (chip && ui_focus_element() == &f->ui.cell_in.w)
        ui_widget_deactivate(&f->ui.cell_in.w);
    return chip;
}

static bool ux_grid_form_event_ppi_chips(struct ux_grid_form *f, bool is_print)
{
    bool chip = false;
    if (f->opts.has_sizing && !is_print) {
        if (ui_button_event(&f->ui.ppi_70))  { ui_input_set_end(&f->ui.ppi, "70");  chip = true; }
        if (ui_button_event(&f->ui.ppi_100)) { ui_input_set_end(&f->ui.ppi, "100"); chip = true; }
        if (ui_button_event(&f->ui.ppi_140)) { ui_input_set_end(&f->ui.ppi, "140"); chip = true; }
    }
    else {
        if (ui_button_event(&f->ui.ppi_150)) { ui_input_set_end(&f->ui.ppi, "150"); chip = true; }
        if (ui_button_event(&f->ui.ppi_300)) { ui_input_set_end(&f->ui.ppi, "300"); chip = true; }
    }
    if (chip && ui_focus_element() == &f->ui.ppi.w)
        ui_widget_deactivate(&f->ui.ppi.w);
    return chip;
}

uint32_t ux_grid_form_event(struct ux_grid_form *f)
{
    assert(f);
    if (f->disabled) return ux_grid_ev_none;

    uint32_t ev = f->opts.has_sizing ? ux_grid_form_event_sizing(f) : ux_grid_ev_none;

    if (ui_dropdown_event(&f->ui.kind))
        ev |= ux_grid_ev_changed | ux_grid_ev_kind | ux_grid_ev_discrete;
    if (ui_dropdown_event(&f->ui.unit))
        ev |= ux_grid_ev_changed | ux_grid_ev_unit | ux_grid_ev_discrete;

    bool is_print = (!f->opts.has_sizing) || (f->mode == map_size_print);
    bool cell_chip = is_print && ux_grid_form_event_cell_chips(f);
    if (cell_chip)
        ev |= ux_grid_ev_changed | ux_grid_ev_cell_in | ux_grid_ev_discrete | ux_grid_ev_break_coal;

    bool ppi_chip = ux_grid_form_event_ppi_chips(f, is_print);
    if (ppi_chip)
        ev |= ux_grid_ev_changed | ux_grid_ev_ppi | ux_grid_ev_discrete | ux_grid_ev_break_coal;

    ev |= ux_grid_form_poll_input(&f->ui.cell_scale, ux_grid_ev_scale, ux_grid_ev_blur_scale);
    if (is_print && !cell_chip)
        ev |= ux_grid_form_poll_input(&f->ui.cell_in, ux_grid_ev_cell_in, ux_grid_ev_blur_in);
    if (!ppi_chip)
        ev |= ux_grid_form_poll_input(&f->ui.ppi, ux_grid_ev_ppi, ux_grid_ev_blur_ppi);

    ux_grid_form_sync_chips(f);
    return ev;
}
