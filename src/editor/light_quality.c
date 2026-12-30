/* light_quality.c
   Rémi Attab (remi.attab@gmail.com), 30 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// tier quality matrix & draft overlay
// -----------------------------------------------------------------------------

constexpr sys_ts editor_draft_slow_ns = 16600ULL * sys_usec;
constexpr sys_ts editor_draft_spike_ns = 33300ULL * sys_usec;
constexpr sys_ts editor_draft_settle_ns = 200ULL * sys_msec;

enum engine_gpu_tier editor_light_resolve_tier(enum map_light_quality q)
{
    switch (q)
    {
    case map_light_quality_high:   { return engine_gpu_tier_high; }
    case map_light_quality_medium: { return engine_gpu_tier_medium; }
    case map_light_quality_low:    { return engine_gpu_tier_low; }
    case map_light_quality_auto:
    default: {
        enum engine_gpu_tier hw = engine_gpu_profile().tier;
        if (hw == engine_gpu_tier_high || hw == engine_gpu_tier_low) return hw;
        return engine_gpu_tier_medium;
    }
    }
}

struct editor_light_tier_params editor_light_tier_defaults(
        enum engine_gpu_tier tier)
{
    switch (tier)
    {
    case engine_gpu_tier_high: {
        return (struct editor_light_tier_params) {
            .base_tier = engine_gpu_tier_high,
            .scale = 1.0f,
            .max_march_steps = 64,
            .roof_sun_taps = 32,
            .max_transit_steps = 128,
            .allow_denoise = true,
            .force_hard_walls = false,
            .allow_soft_objs = true,
            .fast_ao = false,
            .draft = false,
        };
    }
    case engine_gpu_tier_medium: {
        return (struct editor_light_tier_params) {
            .base_tier = engine_gpu_tier_medium,
            .scale = 0.5f,
            .max_march_steps = 32,
            .roof_sun_taps = 16,
            .max_transit_steps = 64,
            .allow_denoise = false,
            .force_hard_walls = false,
            .allow_soft_objs = false,
            .fast_ao = false,
            .draft = false,
        };
    }
    case engine_gpu_tier_low:
    default: {
        return (struct editor_light_tier_params) {
            .base_tier = engine_gpu_tier_low,
            .scale = 0.25f,
            .max_march_steps = 24,
            .roof_sun_taps = 8,
            .max_transit_steps = 32,
            .allow_denoise = false,
            .force_hard_walls = true,
            .allow_soft_objs = false,
            .fast_ao = true,
            .draft = false,
        };
    }
    }
}

struct editor_light_tier_params editor_light_oracle_quality(void)
{
    return editor_light_tier_defaults(engine_gpu_tier_high);
}

struct editor_light_tier_params editor_light_apply_draft(
        struct editor_light_tier_params base)
{
    base.scale = fmaxf(0.25f, 0.5f * base.scale);
    base.allow_denoise = false;
    base.force_hard_walls = true;
    base.allow_soft_objs = false;
    base.max_march_steps = 24;
    base.fast_ao = true;
    base.roof_sun_taps = 8;
    base.max_transit_steps = 32;
    base.draft = true;
    return base;
}

static bool editor_light_tier_params_eq(
        struct editor_light_tier_params a, struct editor_light_tier_params b)
{
    return fabsf(a.scale - b.scale) <= 1e-6f
        && a.max_march_steps == b.max_march_steps
        && a.roof_sun_taps == b.roof_sun_taps
        && a.max_transit_steps == b.max_transit_steps
        && a.allow_denoise == b.allow_denoise
        && a.force_hard_walls == b.force_hard_walls
        && a.allow_soft_objs == b.allow_soft_objs
        && a.fast_ao == b.fast_ao;
}


// -----------------------------------------------------------------------------
// sticky zero-oscillation draft state machine
// -----------------------------------------------------------------------------

bool editor_draft_step(
        struct editor_draft_state *st, struct editor_draft_step_in in)
{
    assert(st);
    if (in.base_tier == engine_gpu_tier_low || in.mode == map_draft_off) {
        st->active = false;
        st->in_gesture = false;
        st->slow_streak = 0;
        return false;
    }

    bool gesture = in.hold || in.cam_impulse;
    if (gesture) {
        if (!st->in_gesture) {
            st->in_gesture = true;
            st->gesture_seq = in.cur_seq;
            st->slow_streak = 0;
        }
        st->last_activity_ts = in.now;
    }

    bool cooldown = false;
    if (!in.hold && st->in_gesture) {
        if (st->active) {
            cooldown = engine_wake_pending(
                    st->last_activity_ts, editor_draft_settle_ns, in.now);
        }
        else if (in.now >= st->last_activity_ts) {
            cooldown = (in.now - st->last_activity_ts) < editor_draft_settle_ns;
        }
    }

    if (!gesture && !cooldown) {
        st->in_gesture = false;
        st->active = false;
        st->slow_streak = 0;
        return false;
    }

    if (in.mode == map_draft_on) {
        st->active = true;
        return true;
    }

    if (!st->active && in.ready.has &&
        in.ready.seq >= st->gesture_seq &&
        (!st->has_eval || in.ready.seq > st->last_eval_seq))
    {
        st->has_eval = true;
        st->last_eval_seq = in.ready.seq;
        if (in.ready.frame_ns >= editor_draft_spike_ns) {
            st->active = true;
        }
        else if (in.ready.frame_ns > editor_draft_slow_ns) {
            if (++st->slow_streak >= 2U) st->active = true;
        }
        else {
            st->slow_streak = 0;
        }
    }

    return st->active;
}

static bool editor_light_is_holding(struct editor *ed)
{
    if (ed->quality.ui_drag_widget && !ui_capture_is(ed->quality.ui_drag_widget))
        ed->quality.ui_drag_widget = nullptr;

    if (ed->pan.active || ed->light.dyn_light_id != map_id_nil ||
        editor_light_gizmo_dragging() || ed->quality.ui_drag_widget != nullptr)
    {
        return true;
    }

    const struct editor_tool_slot *slot = editor_active_slot(ed);
    return slot->ops && slot->ops->is_dragging && slot->ops->is_dragging(slot->state);
}

static struct editor_light_tier_params editor_light_eval_quality(
        struct editor *ed, sys_ts now, struct render_proj cam_world)
{
    enum map_light_quality q_pref = ed->quality.force.active
        ? ed->quality.force.quality : session_light_quality();
    enum map_draft_mode d_pref = ed->quality.force.active
        ? ed->quality.force.draft : session_draft_mode();

    enum engine_gpu_tier base_tier = editor_light_resolve_tier(q_pref);
    struct editor_light_tier_params params = editor_light_tier_defaults(base_tier);

    bool hold = editor_light_is_holding(ed);
    bool cam_impulse = ed->quality.has_cam &&
                       !render_proj_eq(ed->quality.last_cam, cam_world);
    ed->quality.last_cam = cam_world;
    ed->quality.has_cam = true;

    const struct engine_perf_frame *ready = engine_perf_latest_ready();
    uint64_t ready_ns = ready ? locus_max(ready->total.cpu_ns, ready->total.gpu_ns) : 0ULL;

    bool draft = editor_draft_step(&ed->quality, (struct editor_draft_step_in) {
        .mode = d_pref,
        .base_tier = base_tier,
        .hold = hold,
        .cam_impulse = cam_impulse,
        .now = now,
        .cur_seq = engine_perf_cur_seq(),
        .ready = {
            .has = ready != nullptr,
            .seq = ready ? ready->seq : 0ULL,
            .frame_ns = ready_ns,
        },
    });

    return draft ? editor_light_apply_draft(params) : params;
}

static bool editor_settle_draft_cb(void *ctx)
{
    struct editor *ed = ctx;
    if (!ed || !ed->quality.active) return false;
    ed->quality.active = false;
    ed->quality.in_gesture = false;
    ed->quality.slow_streak = 0;
    ed->quality.ui_drag_widget = nullptr;
    ed->quality.has_cam = false;
    engine_redraw();
    return true;
}

void editor_settle_draft(void)
{
    (void) editor_settle_draft_cb(editor_active);
}
