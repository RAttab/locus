#version 450 core

// Fragment shader for roof coverage min/max mip pyramid construction (GL_RG8).
// Pass 0 (u_pass == 0) copies (r, r) from GL_R8 u_src_tex into mip 0;
// passes >= 1 downsample 2x2 footprints to (min(r), max(r)), folding odd
// source edge overhang into the boundary texel to match light_mip.frag.

layout(binding = 0) uniform sampler2D u_src_tex; // GL_R8 (mip 0) or GL_RG8 (mip lvl - 1)

uniform ivec2 u_src_size;                        // [px] dimensions of source texture/mip
uniform ivec2 u_dst_size;                        // [px] dimensions of target mip
uniform int u_pass;                              // [0|1] 0 = seed mip 0 from R8, 1 = 2x2 min/max downsample

out vec4 fs_rg;                                  // GL_RG8: (min_roof, max_roof, 0, 1)


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    ivec2 g = ivec2(gl_FragCoord.xy);                   // [px] target texel
    if (u_pass == 0) {
        float r = texelFetch(u_src_tex, min(g, u_src_size - 1), 0).r;
        fs_rg = vec4(r, r, 0.0, 1.0);
        return;
    }

    ivec2 p0 = g * 2;                                   // [px] top-left child
    ivec2 p1 = min(p0 + ivec2(1, 1), u_src_size - 1);   // [px] bottom-right child

    vec2 s00 = texelFetch(u_src_tex, ivec2(p0.x, p0.y), 0).rg;
    vec2 s10 = texelFetch(u_src_tex, ivec2(p1.x, p0.y), 0).rg;
    vec2 s01 = texelFetch(u_src_tex, ivec2(p0.x, p1.y), 0).rg;
    vec2 s11 = texelFetch(u_src_tex, ivec2(p1.x, p1.y), 0).rg;

    float lo = min(min(s00.r, s10.r), min(s01.r, s11.r));
    float hi = max(max(s00.g, s10.g), max(s01.g, s11.g));

    bool odd_x = (g.x == u_dst_size.x - 1) && ((u_src_size.x & 1) != 0);
    bool odd_y = (g.y == u_dst_size.y - 1) && ((u_src_size.y & 1) != 0);

    if (odd_x) {
        int ex = u_src_size.x - 1;
        vec2 a = texelFetch(u_src_tex, ivec2(ex, p0.y), 0).rg;
        vec2 b = texelFetch(u_src_tex, ivec2(ex, p1.y), 0).rg;
        lo = min(lo, min(a.r, b.r));
        hi = max(hi, max(a.g, b.g));
    }
    if (odd_y) {
        int ey = u_src_size.y - 1;
        vec2 a = texelFetch(u_src_tex, ivec2(p0.x, ey), 0).rg;
        vec2 b = texelFetch(u_src_tex, ivec2(p1.x, ey), 0).rg;
        lo = min(lo, min(a.r, b.r));
        hi = max(hi, max(a.g, b.g));
    }
    if (odd_x && odd_y) {
        vec2 c = texelFetch(u_src_tex, u_src_size - 1, 0).rg;
        lo = min(lo, c.r);
        hi = max(hi, c.g);
    }

    fs_rg = vec4(lo, hi, 0.0, 1.0);
}
