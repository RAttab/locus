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
    shader_mesh,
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

struct shader
{
    const char *name;

    GLuint id;
    GLenum type;
    GLint len;
    const GLchar *src;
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

static constexpr uint8_t db_shader_mesh_vert[] = {
#embed "res/shaders/mesh.vert"
};

static constexpr uint8_t db_shader_mesh_frag[] = {
#embed "res/shaders/mesh.frag"
};

static const char *shaders_db(
        enum render_shader shader, struct shader *vert, struct shader *frag)
{
    switch (shader)
    {

    case shader_quad_prim: {
        vert->name = "quad.vert";
        vert->type = GL_VERTEX_SHADER;
        vert->len = sizeof(db_shader_quad_vert);
        vert->src = (const GLchar *) db_shader_quad_vert;

        frag->name = "quad_prim.frag";
        frag->type = GL_FRAGMENT_SHADER;
        frag->len = sizeof(db_shader_quad_prim_frag);
        frag->src = (const GLchar *) db_shader_quad_prim_frag;

        return "quad_prim";
    }

    case shader_quad_tex: {
        vert->name = "quad.vert";
        vert->type = GL_VERTEX_SHADER;
        vert->len = sizeof(db_shader_quad_vert);
        vert->src = (const GLchar *) db_shader_quad_vert;

        frag->name = "quad_tex.frag";
        frag->type = GL_FRAGMENT_SHADER;
        frag->len = sizeof(db_shader_quad_tex_frag);
        frag->src = (const GLchar *) db_shader_quad_tex_frag;

        return "quad_tex";
    }

    case shader_quad_font: {
        vert->name = "quad.vert";
        vert->type = GL_VERTEX_SHADER;
        vert->len = sizeof(db_shader_quad_vert);
        vert->src = (const GLchar *) db_shader_quad_vert;

        frag->name = "quad_font.frag";
        frag->type = GL_FRAGMENT_SHADER;
        frag->len = sizeof(db_shader_quad_font_frag);
        frag->src = (const GLchar *) db_shader_quad_font_frag;

        return "quad_font";
    }

    case shader_mesh: {
        vert->name = "mesh.vert";
        vert->type = GL_VERTEX_SHADER;
        vert->len = sizeof(db_shader_mesh_vert);
        vert->src = (const GLchar *) db_shader_mesh_vert;

        frag->name = "mesh.frag";
        frag->type = GL_FRAGMENT_SHADER;
        frag->len = sizeof(db_shader_mesh_frag);
        frag->src = (const GLchar *) db_shader_mesh_frag;

        return "mesh";
    }

    default: { assert(false); }
    }
}

static void shaders_compile_shader(GLuint program, struct shader *shader)
{
    shader->id = glCreateShader(shader->type);

    glShaderSource(shader->id, 1, &shader->src, &shader->len);
    glCompileShader(shader->id);

    GLint status = GL_FALSE;
    glGetShaderiv(shader->id, GL_COMPILE_STATUS, &status);
    if (!status) {
        GLint log_len = 0;
        GLchar log[1024] = {0};
        glGetShaderInfoLog(shader->id, sizeof(log), &log_len, log);
        failf("[gl:shader:%s] %.*s", shader->name, (unsigned) log_len, log);
    }

    glAttachShader(program, shader->id);
}

static void shaders_compile_program(enum render_shader shader)
{
    struct shader vert = {0}, frag = {0};
    const char *name = shaders_db(shader, &vert, &frag);

    GLuint program = glCreateProgram();
    shaders_compile_shader(program, &vert);
    shaders_compile_shader(program, &frag);
    glLinkProgram(program);

    GLint status = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &status);
    if (!status) {
        GLint log_len = 0;
        GLchar log[1024] = {0};
        glGetProgramInfoLog(program, sizeof(log), &log_len, log);
        failf("[gl:shader:%s] %.*s", name, (unsigned) log_len, log);
    }

    shaders[shader] = (struct shader_prog) {
        .id = program,
        .u_viewport = glGetUniformLocation(program, "u_viewport"),
        .u_flags = shader == shader_mesh ? glGetUniformLocation(program, "u_flags") : -1,
    };

    glDetachShader(program, vert.id);
    glDetachShader(program, frag.id);
    glDeleteShader(vert.id);
    glDeleteShader(frag.id);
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
