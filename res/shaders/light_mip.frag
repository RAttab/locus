#version 450 core

// Fragment shader for Pass 1b max-height mip pyramid construction (GL_RG16F).
// Performs a conservative 2x2 max() downsample from mip level (lvl - 1) into
// mip level (lvl) up to the 1x1 global h_max, handling odd source dimensions so
// every level-0 texel mapped via `min(p0 >> m, mip_sz - 1)` is bounded above.
// See algos/lighting.html (Section 4.3).
//
// References:
//   - Tevs, Ihrke & Seidel, "Maximum Mipmaps for Fast, Accurate, and Scalable
//     Dynamic Height Field Rendering" (ACM I3D 2008) for conservative max-height
//     mip pyramids enabling empty-space leaping during heightfield raymarching.
//   - Khronos OpenGL 4.5 Specification §9.3.1 (Rendering Feedback Loops):
//     light_gl_build_mips_exec() in src/engine/light_gl.c pins GL_TEXTURE_BASE_LEVEL
//     and GL_TEXTURE_MAX_LEVEL to (lvl - 1) per pass so sampling level 0 reads
//     strictly from (lvl - 1) while writing into attachment mip (lvl).

layout(binding = 0) uniform sampler2D u_src_tex; // GL_RG16F height buffer pinned to mip lvl - 1

uniform ivec2 u_src_size;                        // [px] dimensions of source mip (lvl - 1)
uniform ivec2 u_dst_size;                        // [px] dimensions of target mip (lvl)

out vec4 fs_rg;                                  // GL_RG16F: conservative max(height, opacity)


// -----------------------------------------------------------------------------
// main
// -----------------------------------------------------------------------------

void main()
{
    // Base 2x2 footprint in source mip (lvl - 1); clamp prevents out-of-bounds
    // reads when u_src_size == 1 (1xN or Nx1 edge cases).
    ivec2 g = ivec2(gl_FragCoord.xy);                   // [px] target texel
    ivec2 p0 = g * 2;                                   // [px] top-left child
    ivec2 p1 = min(p0 + ivec2(1, 1), u_src_size - 1);   // [px] bottom-right child

    vec2 m = max(
        max(texelFetch(u_src_tex, ivec2(p0.x, p0.y), 0).rg,
            texelFetch(u_src_tex, ivec2(p1.x, p0.y), 0).rg),
        max(texelFetch(u_src_tex, ivec2(p0.x, p1.y), 0).rg,
            texelFetch(u_src_tex, ivec2(p1.x, p1.y), 0).rg)
    );

    // Odd-dimension conservative overhang: when u_src_size is odd, floor division
    // (u_dst_size = u_src_size >> 1) leaves a trailing 1-texel border strip that
    // the raymarcher folds into the final cell via min(p0 >> m, mip_sz - 1).
    // Fold those trailing texels into the boundary cell so max() never misses a blocker.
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
