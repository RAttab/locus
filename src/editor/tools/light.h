/* light.h
   Rémi Attab (remi.attab@gmail.com), 23 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// constants & shared state
// -----------------------------------------------------------------------------

constexpr unit light_tool_lbl_w = 82;

constexpr uint64_t light_tab_sources  = 1;
constexpr uint64_t light_tab_ambiance = 2;
constexpr uint64_t light_tab_heights  = 3;

enum light_ckey : uint64_t
{
    light_ckey_z = hist_ckey(session_ckey_ns_light, 1),
    light_ckey_radius,
    light_ckey_core,
    light_ckey_intensity,
    light_ckey_softness,
    light_ckey_color,
    light_ckey_edge,
    light_ckey_angle,
    light_ckey_spread,
    light_ckey_cone_soft,
    light_ckey_amb_out_col,
    light_ckey_amb_out_int,
    light_ckey_amb_in_col,
    light_ckey_amb_in_int,
    light_ckey_sun_col,
    light_ckey_sun_int,
    light_ckey_sun_indoor,
    light_ckey_sun_az,
    light_ckey_sun_el,
    light_ckey_sun_soft,
    light_ckey_ao_rad,
    light_ckey_ao_str,
    light_ckey_exposure,
    light_ckey_knee,
    light_ckey_shadow_desat,
    light_ckey_shadow_floor,
    light_ckey_band_soft,
    light_ckey_wheel_z,
    light_ckey_wheel_rad,
    light_ckey_layer_base  = hist_ckey(session_ckey_ns_light, 100),
    light_ckey_create_base = hist_ckey(session_ckey_ns_light, 200),
    light_ckey_gizmo_base  = hist_ckey(session_ckey_ns_light, 1U << 20),
};

struct light_height_row
{
    map_id layer_id;
    struct { char h[24], inf[24]; } id;
    struct ui_label slot;
    struct ui_label name;
    struct ui_slider h;
    struct ui_button inf;
};
typedef arr(struct light_height_row *) light_height_row_arr;

struct light_tool
{
    struct ui_layout_tree layout;
    struct map_light defaults;
    asset_id last_asset_sel;
    uint32_t coal_seq;

    struct
    {
        bool active;
        map_id_arr ids;
    } inspect;

    struct
    {
        bool active;
        bool moved;
        map_id id;
        struct { struct pos px; struct pt w; } start;
        uint64_t ckey;
        hist_id hist;
    } create_drag;

    struct
    {
        ui_node tabs_bar;
        ui_node sources, ambiance;
        struct { ui_node tab, list; } heights;
        ui_node edge_row, angle_row, cone_rows;
    } nodes;

    struct
    {
        struct ui_tabs tabs;

        struct
        {
            struct ui_scroll scroll;
            struct { struct ui_button point, cone; } kind;
            struct ui_checkbox enabled;
            struct ui_slider z, radius, core, intensity, softness;
            struct ui_dropdown falloff, bands;
            struct ui_color color;
            struct { struct ui_checkbox on; struct ui_color col; } edge;
            struct ui_slider angle, spread, cone_soft;
            struct { struct chrome_asset_slot slot; struct ui_button clear; } cookie;
        } src;

        struct
        {
            struct ui_scroll scroll;
            struct
            {
                struct { struct ui_section out, in; } amb;
                struct ui_section sun, shadows, tone;
            } sec;
            struct
            {
                struct ui_dropdown list;
                struct ui_input name;
                struct ui_button save, manage;
            } preset;
            struct
            {
                struct
                {
                    struct ui_checkbox on;
                    struct ui_color color;
                    struct ui_slider intensity;
                } out, in;
            } amb;
            struct
            {
                struct ui_checkbox on;
                struct ui_color color;
                struct ui_slider intensity, indoor, azimuth, elevation, softness;
            } sun;
            struct
            {
                struct ui_checkbox hard_walls, obj_shadows, smooth_objs, soft_objs, denoise;
            } shadows;
            struct
            {
                struct ui_checkbox on;
                struct ui_slider radius, strength;
            } ao;
            struct
            {
                struct ui_slider exposure, knee;
                struct { struct ui_slider desat, floor; } shadow;
                struct { struct ui_dropdown count, scope; struct ui_slider soft; } bands;
            } grade;
        } amb;

        struct
        {
            struct ui_scroll scroll;
            struct strbuf sig;
            light_height_row_arr rows;
        } heights;
    } ui;
};

static inline float light_max_core(float outer)
{
    return fmaxf(0.0f, outer - 0.05f);
}

static inline void light_clamp_core(struct map_light *l)
{
    if (l->radius.core >= l->radius.outer)
        l->radius.core = light_max_core(l->radius.outer);
}

static inline void light_apply_outer_and_aim(
        struct map_light *l, struct pt d, bool aim)
{
    double dist = hypot(d.x, d.y);
    l->radius.outer = (float) locus_bound(
            dist, (double) map_light_min_radius, (double) map_light_max_radius);
    light_clamp_core(l);
    if (aim && dist > 1e-6) {
        double ang = atan2(d.y, d.x);
        if (ang < 0.0) ang += 2.0 * M_PI;
        l->angle = (float) ang;
    }
}

static void light_tool_sync(void *ctx, uint32_t dirty);
static bool light_gizmo_event_ex(struct rect area, bool allow_ground);
static void light_gizmo_start_xy(map_id id, struct pos mp);
static map_id light_pick_marker_at(const struct map *m, struct pt world, double ppc);
