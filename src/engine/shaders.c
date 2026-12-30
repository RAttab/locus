/* shaders.c
   Remi Attab (remi.attab@gmail.com), 24 Sep 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

enum render_shader : unsigned
{
    shader_nil = 0,
    shader_quad_prim,
    shader_quad_tex,
    shader_quad_font,
    shader_brush_mask,
    shader_mesh,
    shader_light_height,
    shader_light_mip,
    shader_light_roof_mip,
    shader_light_ao,
    shader_light_accum,
    shader_light_denoise,
    shader_light_composite,
    shader_light_composite_tiles,
    shader_blur,
    shader_len,
};

struct shader_prog
{
    GLuint id;
    GLint u_viewport;
    GLint u_flags;
};

static struct shader_prog shaders[shader_len];

static const struct shader_prog *shader_get(enum render_shader shader)
{
    assert(shader && shader < shader_len);

    const struct shader_prog *prog = &shaders[shader];
    assert(prog->id);

    return prog;
}


// -----------------------------------------------------------------------------
// populate
// -----------------------------------------------------------------------------

struct shader_src
{
    const char *name;
    const GLchar *src;
    GLint len;
};

struct shader_spec
{
    const char *name;
    struct shader_src vert;
    struct shader_src frag;
    bool has_flags;
    bool no_viewport;
};

static_assert(sizeof(GLchar) == sizeof(uint8_t));

static constexpr uint8_t db_shader_quad_vert[] = {
#embed "res/shaders/quad.vert"
};

static constexpr uint8_t db_shader_quad_prim_frag[] = {
#embed "res/shaders/quad_prim.frag"
};

static constexpr uint8_t db_shader_quad_tex_frag[] = {
#embed "res/shaders/quad_tex.frag"
};

static constexpr uint8_t db_shader_quad_font_frag[] = {
#embed "res/shaders/quad_font.frag"
};

static constexpr uint8_t db_shader_brush_mask_vert[] = {
#embed "res/shaders/brush_mask.vert"
};

static constexpr uint8_t db_shader_brush_mask_frag[] = {
#embed "res/shaders/brush_mask.frag"
};

static constexpr uint8_t db_shader_mesh_vert[] = {
#embed "res/shaders/mesh.vert"
};

static constexpr uint8_t db_shader_mesh_frag[] = {
#embed "res/shaders/mesh.frag"
};

static constexpr uint8_t db_shader_light_height_vert[] = {
#embed "res/shaders/light_height.vert"
};

static constexpr uint8_t db_shader_light_height_frag[] = {
#embed "res/shaders/light_height.frag"
};

static constexpr uint8_t db_shader_light_fs_vert[] = {
#embed "res/shaders/light_fs.vert"
};

static constexpr uint8_t db_shader_light_mip_frag[] = {
#embed "res/shaders/light_mip.frag"
};

static constexpr uint8_t db_shader_light_roof_mip_frag[] = {
#embed "res/shaders/light_roof_mip.frag"
};

static constexpr uint8_t db_shader_light_ao_frag[] = {
#embed "res/shaders/light_ao.frag"
};

static constexpr uint8_t db_shader_light_accum_vert[] = {
#embed "res/shaders/light_accum.vert"
};

static constexpr uint8_t db_shader_light_accum_frag[] = {
#embed "res/shaders/light_accum.frag"
};

static constexpr uint8_t db_shader_light_denoise_frag[] = {
#embed "res/shaders/light_denoise.frag"
};

static constexpr uint8_t db_shader_light_composite_frag[] = {
#embed "res/shaders/light_composite.frag"
};

static constexpr uint8_t db_shader_light_composite_tiles_frag[] = {
#embed "res/shaders/light_composite_tiles.frag"
};

static constexpr uint8_t db_shader_blur_frag[] = {
#embed "res/shaders/blur.frag"
};

#define shader_src_make(n, arr) \
    { .name = (n), .src = (const GLchar *) (arr), .len = (GLint) sizeof(arr) }

static const struct shader_spec shaders_db[shader_len] = {
    [shader_quad_prim] = {
        .name = "quad_prim",
        .vert = shader_src_make("quad.vert", db_shader_quad_vert),
        .frag = shader_src_make("quad_prim.frag", db_shader_quad_prim_frag),
    },
    [shader_quad_tex] = {
        .name = "quad_tex",
        .vert = shader_src_make("quad.vert", db_shader_quad_vert),
        .frag = shader_src_make("quad_tex.frag", db_shader_quad_tex_frag),
    },
    [shader_quad_font] = {
        .name = "quad_font",
        .vert = shader_src_make("quad.vert", db_shader_quad_vert),
        .frag = shader_src_make("quad_font.frag", db_shader_quad_font_frag),
    },
    [shader_brush_mask] = {
        .name = "brush_mask",
        .vert = shader_src_make("brush_mask.vert", db_shader_brush_mask_vert),
        .frag = shader_src_make("brush_mask.frag", db_shader_brush_mask_frag),
    },
    [shader_mesh] = {
        .name = "mesh",
        .vert = shader_src_make("mesh.vert", db_shader_mesh_vert),
        .frag = shader_src_make("mesh.frag", db_shader_mesh_frag),
        .has_flags = true,
    },
    [shader_light_height] = {
        .name = "light_height",
        .vert = shader_src_make("light_height.vert", db_shader_light_height_vert),
        .frag = shader_src_make("light_height.frag", db_shader_light_height_frag),
        .no_viewport = true,
    },
    [shader_light_mip] = {
        .name = "light_mip",
        .vert = shader_src_make("light_fs.vert", db_shader_light_fs_vert),
        .frag = shader_src_make("light_mip.frag", db_shader_light_mip_frag),
        .no_viewport = true,
    },
    [shader_light_roof_mip] = {
        .name = "light_roof_mip",
        .vert = shader_src_make("light_fs.vert", db_shader_light_fs_vert),
        .frag = shader_src_make("light_roof_mip.frag", db_shader_light_roof_mip_frag),
        .no_viewport = true,
    },
    [shader_light_ao] = {
        .name = "light_ao",
        .vert = shader_src_make("light_fs.vert", db_shader_light_fs_vert),
        .frag = shader_src_make("light_ao.frag", db_shader_light_ao_frag),
        .no_viewport = true,
    },
    [shader_light_accum] = {
        .name = "light_accum",
        .vert = shader_src_make("light_accum.vert", db_shader_light_accum_vert),
        .frag = shader_src_make("light_accum.frag", db_shader_light_accum_frag),
        .no_viewport = true,
    },
    [shader_light_denoise] = {
        .name = "light_denoise",
        .vert = shader_src_make("light_fs.vert", db_shader_light_fs_vert),
        .frag = shader_src_make("light_denoise.frag", db_shader_light_denoise_frag),
        .no_viewport = true,
    },
    [shader_light_composite] = {
        .name = "light_composite",
        .vert = shader_src_make("quad.vert", db_shader_quad_vert),
        .frag = shader_src_make("light_composite.frag", db_shader_light_composite_frag),
    },
    [shader_light_composite_tiles] = {
        .name = "light_composite_tiles",
        .vert = shader_src_make("quad.vert", db_shader_quad_vert),
        .frag = shader_src_make("light_composite_tiles.frag", db_shader_light_composite_tiles_frag),
    },
    [shader_blur] = {
        .name = "blur",
        .vert = shader_src_make("light_fs.vert", db_shader_light_fs_vert),
        .frag = shader_src_make("blur.frag", db_shader_blur_frag),
        .no_viewport = true,
    },
};

#undef shader_src_make

static GLuint shaders_compile_stage(GLuint program, GLenum type, struct shader_src stage)
{
    GLuint id = glCreateShader(type);
    glShaderSource(id, 1, &stage.src, &stage.len);
    glCompileShader(id);

    GLint status = GL_FALSE;
    glGetShaderiv(id, GL_COMPILE_STATUS, &status);
    if (!status) {
        GLint log_len = 0;
        GLchar log[1024] = {0};
        glGetShaderInfoLog(id, sizeof(log), &log_len, log);
        failf("[gl:shader:%s] %.*s", stage.name, (int) log_len, log);
    }

    glAttachShader(program, id);
    return id;
}

static void shaders_compile_program(enum render_shader shader)
{
    assert(shader && shader < shader_len);
    const struct shader_spec *spec = &shaders_db[shader];
    assert(spec->name);

    GLuint program = glCreateProgram();
    GLuint vert_id = shaders_compile_stage(program, GL_VERTEX_SHADER, spec->vert);
    GLuint frag_id = shaders_compile_stage(program, GL_FRAGMENT_SHADER, spec->frag);
    glLinkProgram(program);

    GLint status = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (!status) {
        GLint log_len = 0;
        GLchar log[1024] = {0};
        glGetProgramInfoLog(program, sizeof(log), &log_len, log);
        failf("[gl:shader:%s] %.*s", spec->name, (int) log_len, log);
    }

    struct shader_prog prog = {
        .id = program,
        .u_viewport = spec->no_viewport ? -1 : glGetUniformLocation(program, "u_viewport"),
        .u_flags = spec->has_flags ? glGetUniformLocation(program, "u_flags") : -1,
    };
    if (!spec->no_viewport) assert(prog.u_viewport >= 0);
    if (spec->has_flags) assert(prog.u_flags >= 0);
    shaders[shader] = prog;

    glDetachShader(program, vert_id);
    glDetachShader(program, frag_id);
    glDeleteShader(vert_id);
    glDeleteShader(frag_id);
}

static void shaders_init(void)
{
    for (enum render_shader shader = 1; shader < shader_len; ++shader)
        shaders_compile_program(shader);
}

static void shaders_close(void)
{
    for (enum render_shader shader = 1; shader < shader_len; ++shader) {
        if (shaders[shader].id)
            glDeleteProgram(shaders[shader].id);
        shaders[shader] = (struct shader_prog) {0};
    }
}
