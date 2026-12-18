#version 450 core

// Fragment shader for indexed triangle meshes (render_mesh).
// Outputs [linear premul] RGBA with optional texture modulation and
// screen-space ribbon edge anti-aliasing.

in vec2 v_uv;           // [uv] world-tiled or curve arc-length coordinate
in float v_edge;        // [-1..+1] ribbon cross-width coord (0 = center, +-1 = edge)
in vec4 v_col;          // [linear premul] interpolated vertex color

layout(binding = 0) uniform sampler2D u_tex; // [linear premul] sampled mesh texture (when mesh_flag_tex is set)

// Bitmask set per draw command in render_mesh.c / render.c:
const uint mesh_flag_tex        = 1u; // Bit 0: sample u_tex at v_uv
const uint mesh_flag_edge_aa    = 2u; // Bit 1: 1 [px] AA fade at abs(v_edge) == 1
const uint mesh_flag_alpha_mask = 4u; // Bit 2: tint * tex.a wash (ignores tex.rgb)
uniform uint u_flags;                 // active mesh_flag_* bitmask

out vec4 fs_rgba;       // [linear premul]

void main()
{
    vec4 col = v_col;

    if ((u_flags & mesh_flag_tex) != 0u) {
        vec4 tex_col = texture(u_tex, v_uv); // [linear premul]
        col = ((u_flags & mesh_flag_alpha_mask) != 0u)
            ? (v_col * tex_col.a)
            : (col * tex_col);
    }

    if ((u_flags & mesh_flag_edge_aa) != 0u) {
        // v_edge is [-1..+1] across the ribbon; fwidth(v_edge) is its delta per
        // 1 screen [px], so dividing converts distance-to-edge into [px] for a
        // 1 [px] AA ramp regardless of zoom or variable ribbon width.
        float dist_from_edge = 1.0 - abs(v_edge);            // [0..1] in v_edge units
        float px_step = max(fwidth(v_edge), 1e-4);           // v_edge units per 1 [px]
        float edge_alpha = clamp(dist_from_edge / px_step, 0.0, 1.0); // [0..1]
        col *= edge_alpha;
    }

    fs_rgba = col;
}
