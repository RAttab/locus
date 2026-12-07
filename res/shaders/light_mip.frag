#version 450 core

// Pass 1b: 2x2 max() downsample building the max-height mip pyramid (GL_RG16F)
// up to the 1x1 global h_max. Handles odd dimensions conservatively so every
// mip-0 texel (p0 >> m clamped to mip_size - 1) is covered by its parent cell.
// GL_TEXTURE_BASE_LEVEL / GL_TEXTURE_MAX_LEVEL are pinned to lvl - 1 per pass
// in light_gl_build_mips() (src/engine/light_gl.c), so sampling level is always 0.

layout(binding = 0) uniform sampler2D u_src_tex;

uniform ivec2 u_src_size;
uniform ivec2 u_dst_size;

out vec4 fs_rg;

void main()
{
    ivec2 g = ivec2(gl_FragCoord.xy);
    ivec2 p0 = g * 2;
    ivec2 p1 = min(p0 + ivec2(1, 1), u_src_size - 1);

    vec2 m = max(
        max(texelFetch(u_src_tex, ivec2(p0.x, p0.y), 0).rg,
            texelFetch(u_src_tex, ivec2(p1.x, p0.y), 0).rg),
        max(texelFetch(u_src_tex, ivec2(p0.x, p1.y), 0).rg,
            texelFetch(u_src_tex, ivec2(p1.x, p1.y), 0).rg)
    );

    bool odd_x = (g.x == u_dst_size.x - 1) && ((u_src_size.x & 1) != 0);
    bool odd_y = (g.y == u_dst_size.y - 1) && ((u_src_size.y & 1) != 0);

    if (odd_x) {
        int ex = u_src_size.x - 1;
        m = max(m, texelFetch(u_src_tex, ivec2(ex, p0.y), 0).rg);
        m = max(m, texelFetch(u_src_tex, ivec2(ex, p1.y), 0).rg);
    }
    if (odd_y) {
        int ey = u_src_size.y - 1;
        m = max(m, texelFetch(u_src_tex, ivec2(p0.x, ey), 0).rg);
        m = max(m, texelFetch(u_src_tex, ivec2(p1.x, ey), 0).rg);
    }
    if (odd_x && odd_y) {
        m = max(m, texelFetch(u_src_tex, u_src_size - 1, 0).rg);
    }

    fs_rg = vec4(m, 0.0, 1.0);
}
