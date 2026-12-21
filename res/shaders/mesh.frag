#version 450 core

// Fragment shader for indexed triangle meshes (render_mesh).
// Outputs [linear premul] RGBA with optional texture modulation, projective
// cross-width UV/edge un-premultiplication, and screen-space ribbon edge AA.
//
// References:
//   - algos/shaders.html for pipeline flags, projective v/edge, and edge AA.

// -----------------------------------------------------------------------------
// inputs, uniforms & outputs
// -----------------------------------------------------------------------------

in vec2 v_uv;           // [uv] world-tiled or curve arc-length coordinate (v * q when proj_v)
in float v_edge;        // [-1..+1] ribbon cross-width coord (edge * q when proj_v)
in float v_q;           // [0..1] projective v/edge weight
in vec4 v_col;          // [linear premul] interpolated vertex color

layout(binding = 0) uniform sampler2D u_tex; // [linear premul] sampled mesh texture (when mesh_flag_tex is set)

// Bitmask set per draw command in render_mesh.c / render.c:
const uint mesh_flag_tex        = 1u; // Bit 0: sample u_tex at uv
const uint mesh_flag_edge_aa    = 2u; // Bit 1: 1 [px] AA fade at abs(edge) == 1
const uint mesh_flag_alpha_mask = 4u; // Bit 2: tint * tex.a wash (ignores tex.rgb)
const uint mesh_flag_proj_v     = 8u; // Bit 3: divide v_uv.y and v_edge by v_q (tapered ribbons)
uniform uint u_flags;                 // active mesh_flag_* bitmask

out vec4 fs_rgba;       // [linear premul]


// -----------------------------------------------------------------------------
// entry point
// -----------------------------------------------------------------------------

void main()
{
    vec2 uv = v_uv;
    float edge = v_edge;
    if ((u_flags & mesh_flag_proj_v) != 0u) {
        // Floor v_q at 1e-5 to avoid 0/0 at zero-width triangle tips (q = 0).
        float inv_q = 1.0 / max(v_q, 1e-5);
        // Clamp un-premultiplied v to [0, 1] and edge to [-2, 2] so 2x2 quad
        // helper fragments outside the tip cannot blow up texture/fwidth().
        uv.y = clamp(uv.y * inv_q, 0.0, 1.0);
        edge = clamp(edge * inv_q, -2.0, 2.0);
    }

    vec4 col = v_col;

    if ((u_flags & mesh_flag_tex) != 0u) {
        vec4 tex_col = texture(u_tex, uv); // [linear premul]
        col = ((u_flags & mesh_flag_alpha_mask) != 0u)
            ? (v_col * tex_col.a)
            : (col * tex_col);
    }

    if ((u_flags & mesh_flag_edge_aa) != 0u) {
        // edge is [-1..+1] across the ribbon; fwidth(edge) is its delta per
        // 1 screen [px], so dividing converts distance-to-edge into [px] for a
        // 1 [px] AA ramp regardless of zoom or variable ribbon width.
        float dist_from_edge = 1.0 - abs(edge);              // [0..1] in edge units
        float px_step = max(fwidth(edge), 1e-4);             // edge units per 1 [px]
        float edge_alpha = clamp(dist_from_edge / px_step, 0.0, 1.0); // [0..1]
        col *= edge_alpha;
    }

    fs_rgba = col;
}
