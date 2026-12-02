/* render.c
   Remi Attab (remi.attab@gmail.com), 01 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// state
// -----------------------------------------------------------------------------

constexpr render_layer render_layer_cap = 32;
constexpr size_t render_clip_cap = 16;

struct [[gnu::packed]] vertex_prim { float pos[4]; float fg[4]; };
struct [[gnu::packed]] vertex_tex  { float pos[4]; float fg[4]; float tex[2]; };
struct [[gnu::packed]] vertex_font
{
    float pos[4];  // NDC (x, y, z-layer, 1.0)
    float uv[2];   // Normalized top-down atlas UVs
    float fg[4];   // Foreground RGBA
    float halo[4]; // Optional SDF halo RGBA
    float sdf[2];  // [0]: 0 = hinted raster, 1 = SDF; [1]: normalized halo width
};

union vertex_ptr
{
    void *raw;
    struct vertex_prim *prim;
    struct vertex_tex *tex;
    struct vertex_font *font;
};

enum render_type : unsigned
{
    render_type_nil = 0,
    render_type_prim_line,
    render_type_prim_tri,
    render_type_tex,
    render_type_font,
    render_type_len,
};

struct render_cmd
{
    uint32_t offset;
    uint32_t count;
    GLuint texture;
    bool has_clip;
    struct rect clip;
};

struct render_buffer
{
    enum render_type type;

    GLuint vao, vbo, ebo, shader, texture;

    struct { union vertex_ptr data; size_t len, cap, stride; } verts;
    arr(uint32_t) elems;
    arr(struct render_cmd) cmds;
};

struct render_target
{
    struct dim viewport;
    struct rect area;
    struct engine_scale scale;
    uint8_t samples;

    struct
    {
        GLuint fbo;
        GLuint color_rbo;
        GLuint depth_rbo;
    } msaa;

    struct
    {
        GLuint fbo;
        GLuint tex;
        GLuint depth_rbo;
    } resolve;
};

static_assert(sizeof(GLuint) == sizeof(uint32_t));

static struct
{
    struct
    {
        render_layer top, max;
        render_layer stack[render_layer_cap];
        size_t len;
    } layers;

    struct
    {
        struct rect stack[render_clip_cap];
        size_t len;
    } clip;

    struct
    {
        struct render_target *active;
        GLint prev_fbo;
        bool prev_scissor;
        GLint prev_scissor_box[4];
        struct engine_view prev_view;
    } target;

    struct render_buffer buffer[render_layer_cap][render_type_len];
} render;


// -----------------------------------------------------------------------------
// buffer
// -----------------------------------------------------------------------------

// Converts a top-down logical DIP clip rect (in engine_area()) into a bottom-up
// physical framebuffer pixel rect { x, y, w, h } for glScissor().
static void render_scissor_rect(struct rect clip, int32_t out[4])
{
    struct rect area = engine_area();
    struct dim vp = engine_viewport();
    if (area.w <= 0 || area.h <= 0 || vp.w <= 0 || vp.h <= 0 || clip.w <= 0 || clip.h <= 0) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }

    double sx = (double) vp.w / (double) area.w;
    double sy = (double) vp.h / (double) area.h;

    unit px0 = locus_bound((unit) floor((double) clip.x * sx), (unit) 0, vp.w);
    unit px1 = locus_bound((unit) ceil((double) (clip.x + clip.w) * sx), (unit) 0, vp.w);
    unit py0 = locus_bound((unit) floor((double) clip.y * sy), (unit) 0, vp.h);
    unit py1 = locus_bound((unit) ceil((double) (clip.y + clip.h) * sy), (unit) 0, vp.h);

    out[0] = (int32_t) px0;
    out[1] = (int32_t) (vp.h - py1);
    out[2] = (int32_t) locus_max((unit) 0, px1 - px0);
    out[3] = (int32_t) locus_max((unit) 0, py1 - py0);
}

static void render_vao_tex(struct render_buffer *buffer)
{
    struct vertex_tex *verts = buffer->verts.data.tex;

    glVertexAttribPointer(
            0,
            array_len(verts[0].pos), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_tex, pos));
    glEnableVertexAttribArray(0);

    glVertexAttribPointer(
            1,
            array_len(verts[0].fg), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_tex, fg));
    glEnableVertexAttribArray(1);

    glVertexAttribPointer(
            2,
            array_len(verts[0].tex), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_tex, tex));
    glEnableVertexAttribArray(2);
}

static void render_vao_font(struct render_buffer *buffer)
{
    struct vertex_font *verts = buffer->verts.data.font;

    glVertexAttribPointer(
            0,
            array_len(verts[0].pos), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_font, pos));
    glEnableVertexAttribArray(0);

    glVertexAttribPointer(
            1,
            array_len(verts[0].uv), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_font, uv));
    glEnableVertexAttribArray(1);

    glVertexAttribPointer(
            2,
            array_len(verts[0].fg), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_font, fg));
    glEnableVertexAttribArray(2);

    glVertexAttribPointer(
            3,
            array_len(verts[0].halo), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_font, halo));
    glEnableVertexAttribArray(3);

    glVertexAttribPointer(
            4,
            array_len(verts[0].sdf), GL_FLOAT, GL_FALSE,
            sizeof(verts[0]), (void *) offsetof(struct vertex_font, sdf));
    glEnableVertexAttribArray(4);
}

static void render_buffer_init(struct render_buffer *buffer, enum render_type type)
{
    if (likely(buffer->type == type)) return;

    assert(!buffer->type);
    buffer->type = type;

    switch (type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: { buffer->verts.stride = sizeof(struct vertex_prim); break; }
    case render_type_tex:      { buffer->verts.stride = sizeof(struct vertex_tex);  break; }
    case render_type_font:     { buffer->verts.stride = sizeof(struct vertex_font); break; }
    default: { assert(false); }
    }

    if (!engine_has_gl()) return;

    glGenVertexArrays(1, &buffer->vao);
    glBindVertexArray(buffer->vao);

    glGenBuffers(1, &buffer->vbo);
    glBindBuffer(GL_ARRAY_BUFFER, buffer->vbo);

    glGenBuffers(1, &buffer->ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer->ebo);

    switch (type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: {
        buffer->shader = shader_id(shader_prim);
        buffer->texture = 0;

        struct vertex_prim *verts = buffer->verts.data.prim;

        glVertexAttribPointer(
                0,
                array_len(verts[0].pos), GL_FLOAT, GL_FALSE,
                sizeof(verts[0]), (void *) offsetof(struct vertex_prim, pos));
        glEnableVertexAttribArray(0);

        glVertexAttribPointer(
                1,
                array_len(verts[0].fg), GL_FLOAT, GL_FALSE,
                sizeof(verts[0]), (void *) offsetof(struct vertex_prim, fg));
        glEnableVertexAttribArray(1);

        break;
    }

    case render_type_tex: {
        buffer->shader = shader_id(shader_tex);
        buffer->texture = 0;
        render_vao_tex(buffer);
        break;
    }

    case render_type_font: {
        buffer->shader = shader_id(shader_font);
        buffer->texture = fonts_tex();
        render_vao_font(buffer);
        break;
    }

    default: { assert(false); }
    }

    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glBindVertexArray(0);
}

static void render_buffer_close(struct render_buffer *buffer)
{
    if (!buffer->type) return;

    arr_free(&buffer->cmds);
    arr_free(&buffer->elems);
    mem_free(buffer->verts.data.raw);

    if (engine_has_gl()) {
        glDeleteBuffers(1, &buffer->ebo);
        glDeleteBuffers(1, &buffer->vbo);
        glDeleteVertexArrays(1, &buffer->vao);
    }

    *buffer = (struct render_buffer) {0};
}

static void render_buffer_reserve_vertex(struct render_buffer *buffer, size_t len)
{
    buffer->verts.data.raw = arr_raw_grow(
            buffer->verts.data.raw, buffer->verts.len, &buffer->verts.cap,
            buffer->verts.stride, len, 128);
}

static union vertex_ptr render_buffer_push_vertex(struct render_buffer *buffer)
{
    assert(buffer->type);
    assert(buffer->verts.len < buffer->verts.cap);

    union vertex_ptr ptr = {0};
    switch (buffer->type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: { ptr.prim = buffer->verts.data.prim + buffer->verts.len; break; }
    case render_type_tex: { ptr.tex = buffer->verts.data.tex + buffer->verts.len; break; }
    case render_type_font: { ptr.font = buffer->verts.data.font + buffer->verts.len; break; }
    default: { assert(false); }
    }

    buffer->verts.len++;
    return ptr;
}

static void render_buffer_reserve_index(struct render_buffer *buffer, size_t len)
{
    arr_grow(&buffer->elems, len);
}

static bool render_clip_active(struct rect *out)
{
    if (!render.clip.len) return false;
    *out = render.clip.stack[render.clip.len - 1];
    return true;
}

static void render_buffer_push_index_tex(
        struct render_buffer *buffer, union vertex_ptr ptr, GLuint texture)
{
    assert(buffer->type);
    assert(buffer->elems.len < buffer->elems.cap);

    assert(ptr.raw >= buffer->verts.data.raw);
    assert(ptr.raw < buffer->verts.data.raw + buffer->verts.len * buffer->verts.stride);

    ptrdiff_t index = 0;
    switch (buffer->type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: { index = ptr.prim - buffer->verts.data.prim; break; }
    case render_type_tex: { index = ptr.tex - buffer->verts.data.tex; break; }
    case render_type_font: { index = ptr.font - buffer->verts.data.font; break; }
    default: { assert(false); }
    }

    assert(index >= 0 && index < UINT32_MAX);
    assert(buffer->elems.len < UINT32_MAX);

    struct rect clip = {0};
    bool has_clip = render_clip_active(&clip);
    struct render_cmd *last = arr_last(&buffer->cmds);

    if (likely(last
            && last->texture == texture
            && last->has_clip == has_clip
            && (!has_clip || rect_eq(last->clip, clip))))
        last->count++;
    else {
        arr_push(&buffer->cmds, {
            .offset = (uint32_t) buffer->elems.len,
            .count = 1,
            .texture = texture,
            .has_clip = has_clip,
            .clip = clip,
        });
    }

    buffer->elems.v[buffer->elems.len++] = (uint32_t) index;
}

static void render_buffer_push_index(struct render_buffer *buffer, union vertex_ptr ptr)
{
    render_buffer_push_index_tex(buffer, ptr, 0);
}

static void render_buffer_clear(struct render_buffer *buffer)
{
    buffer->verts.len = 0;
    arr_clear(&buffer->elems);
    arr_clear(&buffer->cmds);
}

static void render_buffer_draw(struct render_buffer *buffer)
{
    if (!engine_has_gl()) return;
    if (!buffer->type || !buffer->verts.len) return;

    glBindVertexArray(buffer->vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer->vbo);
    glBufferData(
            GL_ARRAY_BUFFER,
            buffer->verts.len * buffer->verts.stride,
            buffer->verts.data.raw,
            GL_DYNAMIC_DRAW);
    glBufferData(
            GL_ELEMENT_ARRAY_BUFFER,
            buffer->elems.len * sizeof(*buffer->elems.v),
            buffer->elems.v,
            GL_DYNAMIC_DRAW);

    GLenum draw = GL_TRIANGLES, texture = 0;
    switch (buffer->type)
    {
    case render_type_prim_line: { draw = GL_LINES; break; }
    case render_type_tex:
    case render_type_font: { texture = GL_TEXTURE_2D; break; }
    default: { break; }
    }

    glUseProgram(buffer->shader);
    GLuint bound_tex = 0;
    if (buffer->type == render_type_font) {
        bound_tex = buffer->texture;
        glBindTexture(texture, bound_tex);
    }

    static_assert(sizeof(*buffer->elems.v) == 4); // Matches GL_UNSIGNED_INT below.

    bool scissor = false;
    for (size_t i = 0; i < buffer->cmds.len; ++i) {
        const struct render_cmd *cmd = &buffer->cmds.v[i];
        if (!cmd->count) continue;

        if (buffer->type == render_type_tex && cmd->texture != bound_tex) {
            bound_tex = cmd->texture;
            glBindTexture(GL_TEXTURE_2D, bound_tex);
        }

        if (cmd->has_clip) {
            int32_t sc[4] = {0};
            render_scissor_rect(cmd->clip, sc);
            if (sc[2] <= 0 || sc[3] <= 0) continue;

            if (!scissor) { glEnable(GL_SCISSOR_TEST); scissor = true; }
            glScissor(sc[0], sc[1], sc[2], sc[3]);
        }
        else if (scissor) { glDisable(GL_SCISSOR_TEST); scissor = false; }

        const void *off = (const void *) ((uintptr_t) cmd->offset * sizeof(*buffer->elems.v));
        glDrawElements(draw, (GLsizei) cmd->count, GL_UNSIGNED_INT, off);
    }

    if (scissor) glDisable(GL_SCISSOR_TEST);
    if (texture && bound_tex) glBindTexture(texture, 0);
    glUseProgram(0);

    glBindVertexArray(0);
}

static struct render_buffer *render_buffer(
        render_layer layer, enum render_type type)
{
    assert(layer < render.layers.top);
    struct render_buffer *buffer = &render.buffer[layer][type];

    render_buffer_init(buffer, type);
    return buffer;
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

static void render_init(void)
{
    if (!engine_has_gl()) return;

    glEnable(GL_MULTISAMPLE);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
}

static void render_reset_buffers(void)
{
    for (render_layer layer = 0; layer < render.layers.max; ++layer)
        for (enum render_type type = 0; type < render_type_len; ++type)
            render_buffer_clear(&render.buffer[layer][type]);

    render.layers.top = render.layers.max = render.layers.len = 0;
    render.clip.len = 0;
}

static void render_close(void)
{
    for (render_layer layer = 0; layer < render_layer_cap; ++layer)
        for (enum render_type type = 0; type < render_type_len; ++type)
            render_buffer_close(&render.buffer[layer][type]);

    render.layers = (typeof(render.layers)) {0};
    render.clip = (typeof(render.clip)) {0};
    render.target = (typeof(render.target)) {0};
}

void render_clear(void)
{
    if (engine_has_gl())
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    render_reset_buffers();
}

void render_draw(void)
{
    if (render.layers.len)
        errf("unbalanced layer stack: %zu", render.layers.len);
    if (render.clip.len)
        errf("unbalanced clip stack: %zu", render.clip.len);

    for (render_layer layer = 0; layer < render.layers.max; ++layer)
        for (enum render_type type = 0; type < render_type_len; ++type)
            render_buffer_draw(&render.buffer[layer][type]);

    if (engine_window() && !render.target.active)
        glfwSwapBuffers(engine_window());
}

render_layer render_layer_push(render_layer n)
{
    assert(n + render.layers.top < render_layer_cap);
    assert(render.layers.len + 1 < render_layer_cap);

    render_layer prev = render.layers.top;
    render.layers.top += n;
    render.layers.max = locus_max(render.layers.max, render.layers.top);

    render.layers.stack[render.layers.len] = prev;
    render.layers.len++;

    return prev;
}

render_layer render_layer_push_max(void)
{
    assert(render.layers.max >= render.layers.top);
    render_layer max = render.layers.max;
    render_layer_push((max - render.layers.top) + 1);
    return max;
}

void render_layer_pop(void)
{
    assert(render.layers.len);

    render.layers.len--;
    render.layers.top = render.layers.stack[render.layers.len];
}

void render_clip_push(struct rect clip)
{
    assert(render.clip.len < render_clip_cap);

    if (clip.w < 0) clip.w = 0;
    if (clip.h < 0) clip.h = 0;

    if (render.clip.len) {
        struct rect parent = render.clip.stack[render.clip.len - 1];
        unit x0 = locus_max(clip.x, parent.x);
        unit y0 = locus_max(clip.y, parent.y);
        unit x1 = locus_min(clip.x + clip.w, parent.x + parent.w);
        unit y1 = locus_min(clip.y + clip.h, parent.y + parent.h);
        clip = make_rect(x0, y0, locus_max((unit) 0, x1 - x0), locus_max((unit) 0, y1 - y0));
    }

    render.clip.stack[render.clip.len++] = clip;
}

void render_clip_pop(void)
{
    assert(render.clip.len);
    render.clip.len--;
}


// -----------------------------------------------------------------------------
// primitives
// -----------------------------------------------------------------------------

// We do our projection math with doubles because some of the coordinate systems
// won't fit in floats leading to inaccurate results. Once everything's been
// normalized to the [-1, +1] range, we can truncate to float without any
// signifcant loss of precision.
static inline float render_project_ndc(double v, double o, double n)
{
    return (float) ((((v - o) * 2.0) / n) - 1.0);
}

static inline void render_project_pos_f(
        float out[4], render_layer layer, double px, double py, struct rect area)
{
    out[0] = render_project_ndc(px, area.x, area.w);
    out[1] = -render_project_ndc(py, area.y, area.h);
    out[2] = (float) (-(((double) layer) / render_layer_cap / 2.0));
    out[3] = 1.0f;
}

static inline void render_project_pos(
        float out[4], render_layer layer, struct pos pos, struct rect area)
{
    render_project_pos_f(out, layer, (double) pos.x, (double) pos.y, area);
}

static inline void render_project_rgba(float out[4], struct rgba rgba)
{
    out[0] = (float) rgba.r / UINT8_MAX;
    out[1] = (float) rgba.g / UINT8_MAX;
    out[2] = (float) rgba.b / UINT8_MAX;
    out[3] = (float) rgba.a / UINT8_MAX;
}

static inline union vertex_ptr render_push_prim(
        struct render_buffer *buffer,
        render_layer layer, struct pos pos, struct rect area, struct rgba fg)
{
    union vertex_ptr v = render_buffer_push_vertex(buffer);
    render_project_pos(v.prim->pos, layer, pos, area);
    render_project_rgba(v.prim->fg, fg);
    return v;
}

void render_line(render_layer layer, struct rgba fg, struct line line)
{
    render_line_a(layer, fg, line, engine_area());
}

void render_line_a(render_layer layer, struct rgba fg, struct line line, struct rect area)
{
    render_line_gradient_a(layer, fg, line.a, fg, line.b, area);
}

void render_line_gradient(
        render_layer layer,
        struct rgba a_fg, struct pos a,
        struct rgba b_fg, struct pos b)
{
    render_line_gradient_a(layer, a_fg, a, b_fg, b, engine_area());
}

void render_line_gradient_a(
        render_layer layer,
        struct rgba a_fg, struct pos a,
        struct rgba b_fg, struct pos b,
        struct rect area)
{
    struct render_buffer *buffer = render_buffer(layer, render_type_prim_line);
    render_buffer_reserve_vertex(buffer, 2);
    render_buffer_reserve_index(buffer, 2);

    union vertex_ptr va = render_push_prim(buffer, layer, a, area, a_fg);
    union vertex_ptr vb = render_push_prim(buffer, layer, b, area, b_fg);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
}

void render_triangle(render_layer layer, struct rgba fg, struct triangle tri)
{
    render_triangle_a(layer, fg, tri, engine_area());
}

void render_triangle_a(render_layer layer, struct rgba fg, struct triangle tri, struct rect area)
{
    struct render_buffer *buffer = render_buffer(layer, render_type_prim_tri);
    render_buffer_reserve_vertex(buffer, 3);
    render_buffer_reserve_index(buffer, 3);

    union vertex_ptr va = render_push_prim(buffer, layer, tri.a, area, fg);
    union vertex_ptr vb = render_push_prim(buffer, layer, tri.b, area, fg);
    union vertex_ptr vc = render_push_prim(buffer, layer, tri.c, area, fg);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vc);
}


void render_rect_line(render_layer layer, struct rgba fg, struct rect r)
{
    render_rect_line_a(layer, fg, r, engine_area());
}

void render_rect_line_a(render_layer layer, struct rgba fg, struct rect r, struct rect area)
{
    struct render_buffer *buffer = render_buffer(layer, render_type_prim_line);
    render_buffer_reserve_vertex(buffer, 4);
    render_buffer_reserve_index(buffer, 8);

    union vertex_ptr va = render_push_prim(buffer, layer, make_pos(r.x, r.y), area, fg);
    union vertex_ptr vb = render_push_prim(buffer, layer, make_pos(r.x + r.w, r.y), area, fg);
    union vertex_ptr vc = render_push_prim(buffer, layer, make_pos(r.x + r.w, r.y + r.h), area, fg);
    union vertex_ptr vd = render_push_prim(buffer, layer, make_pos(r.x, r.y + r.h), area, fg);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);

    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vc);

    render_buffer_push_index(buffer, vc);
    render_buffer_push_index(buffer, vd);

    render_buffer_push_index(buffer, vd);
    render_buffer_push_index(buffer, va);
}

void render_rect_fill(render_layer layer, struct rgba fg, struct rect r)
{
    render_rect_fill_a(layer, fg, r, engine_area());
}

void render_rect_fill_a(render_layer layer, struct rgba fg, struct rect r, struct rect area)
{
    if (r.w <= 0 || r.h <= 0) return;

    struct render_buffer *buffer = render_buffer(layer, render_type_prim_tri);
    render_buffer_reserve_vertex(buffer, 4);
    render_buffer_reserve_index(buffer, 6);

    union vertex_ptr va = render_push_prim(buffer, layer, make_pos(r.x, r.y), area, fg);
    union vertex_ptr vb = render_push_prim(buffer, layer, make_pos(r.x + r.w, r.y), area, fg);
    union vertex_ptr vc = render_push_prim(buffer, layer, make_pos(r.x, r.y + r.h), area, fg);
    union vertex_ptr vd = render_push_prim(buffer, layer, make_pos(r.x + r.w, r.y + r.h), area, fg);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vd);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vc);
    render_buffer_push_index(buffer, vd);
}


void render_circle_line(
        render_layer layer,
        struct rgba fg, struct pos pos,
        unit radius, size_t arcs)
{
    render_circle_line_a(layer, fg, pos, radius, arcs, engine_area());
}

void render_circle_line_a(
        render_layer layer,
        struct rgba fg, struct pos pos,
        unit radius, const size_t arcs,
        struct rect area)
{
    const size_t vn = arcs * 4;
    const float ar = 2 * f32_pi / vn;

    struct render_buffer *buffer = render_buffer(layer, render_type_prim_line);
    render_buffer_reserve_vertex(buffer, vn);
    render_buffer_reserve_index(buffer, vn * 2);

    float c[4] = {0};
    render_project_rgba(c, fg);

    union vertex_ptr vp[vn + 1];
    for (size_t i = 0; i < vn; ++i) {
        struct pos p = {
            .x = pos.x + (unit) (radius * cos(i * ar)),
            .y = pos.y + (unit) (radius * sin(i * ar)),
        };

        union vertex_ptr *v = vp + i;
        *v = render_buffer_push_vertex(buffer);
        render_project_pos(v->prim->pos, layer, p, area);
        memcpy(v->prim->fg, c, sizeof(v->prim->fg));
    }

    vp[vn] = vp[0];
    for (size_t i = 0; i < vn; ++i) {
        render_buffer_push_index(buffer, vp[i]);
        render_buffer_push_index(buffer, vp[i + 1]);
    }
}

void render_circle_fill(
        render_layer layer,
        struct rgba center, struct rgba edge,
        struct pos pos, unit radius, size_t arcs)
{
    render_circle_fill_a(layer, center, edge, pos, radius, arcs, engine_area());
}

void render_circle_fill_a(
        render_layer layer,
        struct rgba center, struct rgba edge,
        struct pos pos, unit radius, const size_t arcs,
        struct rect area)
{
    const size_t vn = arcs * 4;
    const float ar = 2 * f32_pi / vn;

    struct render_buffer *buffer = render_buffer(layer, render_type_prim_tri);
    render_buffer_reserve_vertex(buffer, 1 + vn);
    render_buffer_reserve_index(buffer, vn * 3);

    union vertex_ptr vx = render_push_prim(buffer, layer, pos, area, center);

    float e[4] = {0};
    render_project_rgba(e, edge);

    union vertex_ptr vp[vn + 1];
    for (size_t i = 0; i < vn; ++i) {
        struct pos p = {
            .x = pos.x + (unit) (radius * cos(i * ar)),
            .y = pos.y + (unit) (radius * sin(i * ar)),
        };

        union vertex_ptr *v = vp + i;
        *v = render_buffer_push_vertex(buffer);
        render_project_pos(v->prim->pos, layer, p, area);
        memcpy(v->prim->fg, e, sizeof(v->prim->fg));
    }

    vp[vn] = vp[0];
    for (size_t i = 0; i < vn; ++i) {
        render_buffer_push_index(buffer, vx);
        render_buffer_push_index(buffer, vp[i]);
        render_buffer_push_index(buffer, vp[i + 1]);
    }
}

static inline union vertex_ptr render_push_tex(
        struct render_buffer *buffer,
        render_layer layer, struct pos pos, struct rect area,
        float u, float v, const float fg[4])
{
    union vertex_ptr vp = render_buffer_push_vertex(buffer);
    render_project_pos(vp.tex->pos, layer, pos, area);
    memcpy(vp.tex->fg, fg, sizeof(vp.tex->fg));
    vp.tex->tex[0] = u;
    vp.tex->tex[1] = v;
    return vp;
}

void render_tex(render_layer layer, uint32_t tex, struct rgba tint, struct rect dst, struct uv uv)
{
    render_tex_a(layer, tex, tint, dst, uv, engine_area());
}

void render_tex_a(
        render_layer layer, uint32_t tex, struct rgba tint, struct rect dst,
        struct uv uv, struct rect area)
{
    assert(tex);
    if (dst.w <= 0 || dst.h <= 0) return;

    struct render_buffer *buffer = render_buffer(layer, render_type_tex);
    render_buffer_reserve_vertex(buffer, 4);
    render_buffer_reserve_index(buffer, 6);

    float fg[4] = {0};
    render_project_rgba(fg, tint);

    union vertex_ptr va = render_push_tex(
            buffer, layer, make_pos(dst.x, dst.y), area, uv.u0, uv.v0, fg);
    union vertex_ptr vb = render_push_tex(
            buffer, layer, make_pos(dst.x + dst.w, dst.y), area, uv.u1, uv.v0, fg);
    union vertex_ptr vc = render_push_tex(
            buffer, layer, make_pos(dst.x, dst.y + dst.h), area, uv.u0, uv.v1, fg);
    union vertex_ptr vd = render_push_tex(
            buffer, layer, make_pos(dst.x + dst.w, dst.y + dst.h), area, uv.u1, uv.v1, fg);

    render_buffer_push_index_tex(buffer, va, tex);
    render_buffer_push_index_tex(buffer, vb, tex);
    render_buffer_push_index_tex(buffer, vd, tex);

    render_buffer_push_index_tex(buffer, va, tex);
    render_buffer_push_index_tex(buffer, vc, tex);
    render_buffer_push_index_tex(buffer, vd, tex);
}


// -----------------------------------------------------------------------------
// text
// -----------------------------------------------------------------------------

static inline union vertex_ptr render_push_font(
        struct render_buffer *buffer,
        render_layer layer, double px, double py, struct rect area,
        float u, float v, const float fg[4], const float halo[4],
        float sdf_mode, float halo_dist)
{
    union vertex_ptr vp = render_buffer_push_vertex(buffer);
    render_project_pos_f(vp.font->pos, layer, px, py, area);
    vp.font->uv[0] = u;
    vp.font->uv[1] = v;
    memcpy(vp.font->fg, fg, sizeof(vp.font->fg));
    memcpy(vp.font->halo, halo, sizeof(vp.font->halo));
    vp.font->sdf[0] = sdf_mode;
    vp.font->sdf[1] = halo_dist;
    return vp;
}

// Emits one glyph quad (4 vertices, 2 triangles) into the deferred layer buffer.
static void render_text_push_quad(
        struct render_buffer *buffer,
        render_layer layer, struct rect area,
        double gx0, double gy0, double gx1, double gy1,
        float u0, float v0, float u1, float v1,
        struct rgba fg, struct rgba halo,
        float sdf_mode, float halo_dist)
{
    if (gx1 <= gx0 || gy1 <= gy0) return;

    float fg_f[4] = {0}, halo_f[4] = {0};
    render_project_rgba(fg_f, fg);
    render_project_rgba(halo_f, halo);

    union vertex_ptr va = render_push_font(
            buffer, layer, gx0, gy0, area, u0, v0, fg_f, halo_f, sdf_mode, halo_dist);
    union vertex_ptr vb = render_push_font(
            buffer, layer, gx1, gy0, area, u1, v0, fg_f, halo_f, sdf_mode, halo_dist);
    union vertex_ptr vc = render_push_font(
            buffer, layer, gx0, gy1, area, u0, v1, fg_f, halo_f, sdf_mode, halo_dist);
    union vertex_ptr vd = render_push_font(
            buffer, layer, gx1, gy1, area, u1, v1, fg_f, halo_f, sdf_mode, halo_dist);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vd);

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vc);
    render_buffer_push_index(buffer, vd);
}

void render_text(
        render_layer layer, struct font_spec spec,
        struct rgba fg, struct pos pos, struct str text)
{
    render_text_halo_a(layer, spec, fg, rgba_nil(), 0.0f, pos, engine_area(), text);
}

void render_text_a(
        render_layer layer, struct font_spec spec,
        struct rgba fg, struct pos pos, struct rect area, struct str text)
{
    render_text_halo_a(layer, spec, fg, rgba_nil(), 0.0f, pos, area, text);
}

void render_text_halo_a(
        render_layer layer, struct font_spec spec,
        struct rgba fg, struct rgba halo, float halo_px,
        struct pos pos, struct rect area, struct str text)
{
    if (!text.len) return;

    struct render_buffer *buffer = render_buffer(layer, render_type_font);
    render_buffer_reserve_vertex(buffer, 4 * text.len);
    render_buffer_reserve_index(buffer, 6 * text.len);

    // Convert halo_px (logical draw units) into SDF texel distance, then into
    // normalized [0, 0.5) shader units (FreeType maps [-spread, +spread] onto
    // [0.0, 1.0], so 2 * font_sdf_spread texels = 1.0 normalized distance).
    // Capped at 0.45 to stay inside the padded SDF quad edge.
    float sdf_mode = spec.mode == font_mode_sdf ? 1.0f : 0.0f;
    float halo_dist = 0.0f;
    if (spec.mode == font_mode_sdf && !rgba_is_nil(halo) && halo_px > 0.0f) {
        float sdf_halo_px = halo_px * ((float) font_sdf_px / (float) locus_max(spec.px, (uint16_t) 1));
        halo_dist = locus_bound(sdf_halo_px / (2.0f * font_sdf_spread), 0.0f, 0.45f);
    }

    const char *it = text.str;
    const char *end = text.str + text.len;

    struct engine_scale scale = fonts_scale();
    double sdf_scale = spec.mode == font_mode_sdf
        ? ((double) spec.px / (double) font_sdf_px)
        : 1.0;

    // pos.y is the top of the text box; shift down by ascent to get the glyph
    // baseline (screen Y grows downward, while FreeType bearing_y grows upward).
    struct font_pen pen = font_pen_init(spec);

    while (it < end) {
        uint32_t cp = str_utf8_decode(&it, end);
        if (cp == '\n') {
            font_pen_newline(&pen);
            continue;
        }
        if (str_is_ctrl(cp)) continue;

        double adv = 0.0;
        const struct font_glyph *g = font_pen_step(&pen, cp, &adv);
        if (!g) continue;

        double draw_x = (double) pos.x + pen.x;
        double baseline_y = (double) (pos.y + pen.y + pen.metrics.ascent);
        pen.x += adv;
        if (!g->bmp.w || !g->bmp.h) continue;

        double gx0 = 0.0, gy0 = 0.0, gx1 = 0.0, gy1 = 0.0;
        if (spec.mode == font_mode_raster) {
            // Snap pen & baseline to physical framebuffer pixels so hinted
            // UI glyphs align 1:1 with physical texels across all DPIs.
            double snap_x = round(draw_x * (double) scale.x) / (double) scale.x;
            double snap_y = round(baseline_y * (double) scale.y) / (double) scale.y;
            gx0 = snap_x + ((double) g->bearing.x / (double) scale.x);
            gy0 = snap_y - ((double) g->bearing.y / (double) scale.y);
            gx1 = gx0 + ((double) g->bmp.w / (double) scale.x);
            gy1 = gy0 + ((double) g->bmp.h / (double) scale.y);
        }
        else {
            // SDF glyphs are cached at font_sdf_px and scaled freely to spec.px.
            gx0 = draw_x + ((double) g->bearing.x * sdf_scale);
            gy0 = baseline_y - ((double) g->bearing.y * sdf_scale);
            gx1 = gx0 + ((double) g->bmp.w * sdf_scale);
            gy1 = gy0 + ((double) g->bmp.h * sdf_scale);
        }

        render_text_push_quad(
                buffer, layer, area,
                gx0, gy0, gx1, gy1,
                g->uv.u0, g->uv.v0, g->uv.u1, g->uv.v1,
                fg, halo, sdf_mode, halo_dist);
    }
}


// -----------------------------------------------------------------------------
// target
// -----------------------------------------------------------------------------

static void render_target_init_gl(struct render_target *t)
{
    assert(engine_has_gl());
    assert(t->viewport.w > 0 && t->viewport.h > 0);

    GLsizei w = (GLsizei) t->viewport.w;
    GLsizei h = (GLsizei) t->viewport.h;

    GLint prev_draw = 0, prev_read = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);

    glGenTextures(1, &t->resolve.tex);
    glBindTexture(GL_TEXTURE_2D, t->resolve.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenFramebuffers(1, &t->resolve.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t->resolve.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->resolve.tex, 0);

    if (t->samples == 0) {
        glGenRenderbuffers(1, &t->resolve.depth_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, t->resolve.depth_rbo);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(
                GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->resolve.depth_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }

    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE)
        failf("[gl:fbo] incomplete resolve framebuffer (0x%x)", status);

    if (t->samples > 0) {
        glGenRenderbuffers(1, &t->msaa.color_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, t->msaa.color_rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, t->samples, GL_RGBA8, w, h);

        glGenRenderbuffers(1, &t->msaa.depth_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, t->msaa.depth_rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, t->samples, GL_DEPTH_COMPONENT24, w, h);
        glBindRenderbuffer(GL_RENDERBUFFER, 0);

        glGenFramebuffers(1, &t->msaa.fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, t->msaa.fbo);
        glFramebufferRenderbuffer(
                GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t->msaa.color_rbo);
        glFramebufferRenderbuffer(
                GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t->msaa.depth_rbo);

        status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (status != GL_FRAMEBUFFER_COMPLETE)
            failf("[gl:fbo] incomplete msaa framebuffer (0x%x)", status);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) prev_draw);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) prev_read);
}

static void render_target_destroy_gl(struct render_target *t)
{
    if (!engine_has_gl()) return;

    if (t->msaa.fbo) glDeleteFramebuffers(1, &t->msaa.fbo);
    if (t->msaa.color_rbo) glDeleteRenderbuffers(1, &t->msaa.color_rbo);
    if (t->msaa.depth_rbo) glDeleteRenderbuffers(1, &t->msaa.depth_rbo);

    if (t->resolve.fbo) glDeleteFramebuffers(1, &t->resolve.fbo);
    if (t->resolve.tex) glDeleteTextures(1, &t->resolve.tex);
    if (t->resolve.depth_rbo) glDeleteRenderbuffers(1, &t->resolve.depth_rbo);

    t->msaa = (typeof(t->msaa)) {0};
    t->resolve = (typeof(t->resolve)) {0};
}

void render_target_free(struct render_target *t)
{
    if (!t) return;
    assert(render.target.active != t);
    render_target_destroy_gl(t);
    mem_free(t);
}

[[gnu::noipa]]
struct render_target *render_target_alloc(struct render_target_opts opts)
{
    assert(engine_has_gl());
    assert(opts.viewport.w > 0 && opts.viewport.h > 0);
    assert(opts.viewport.w <= INT32_MAX && opts.viewport.h <= INT32_MAX);

    if (rect_is_nil(opts.area))
        opts.area = make_rect(0, 0, opts.viewport.w, opts.viewport.h);
    assert(opts.area.w > 0 && opts.area.h > 0);

    if (opts.scale.x <= 0.0f) opts.scale.x = 1.0f;
    if (opts.scale.y <= 0.0f) opts.scale.y = 1.0f;

    uint8_t samples = opts.samples;
    if (samples > 0) {
        GLint max_samples = 0;
        glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
        if (max_samples <= 0) samples = 0;
        else samples = (uint8_t) locus_min((GLint) samples, locus_min(max_samples, (GLint) UINT8_MAX));
    }

    struct render_target *t = mem_alloc_t(t);
    *t = (struct render_target) {
        .viewport = opts.viewport,
        .area = opts.area,
        .scale = opts.scale,
        .samples = samples,
    };

    render_target_init_gl(t);
    return t;
}

void render_target_resize(struct render_target *t, struct dim viewport, struct rect area)
{
    assert(t);
    assert(render.target.active != t);
    assert(viewport.w > 0 && viewport.h > 0);
    assert(viewport.w <= INT32_MAX && viewport.h <= INT32_MAX);

    if (rect_is_nil(area))
        area = make_rect(0, 0, viewport.w, viewport.h);
    assert(area.w > 0 && area.h > 0);

    t->area = area;
    if (t->viewport.w == viewport.w && t->viewport.h == viewport.h)
        return;

    t->viewport = viewport;
    render_target_destroy_gl(t);
    render_target_init_gl(t);
}

struct dim render_target_viewport(const struct render_target *t)
{
    assert(t);
    return t->viewport;
}

struct rect render_target_area(const struct render_target *t)
{
    assert(t);
    return t->area;
}

uint32_t render_target_tex(const struct render_target *t)
{
    assert(t);
    return (uint32_t) t->resolve.tex;
}

void render_target_begin(struct render_target *t, struct rgba clear)
{
    assert(t);
    assert(engine_has_gl());
    assert(!render.layers.len && !render.layers.max);
    assert(!render.clip.len);
    assert(!render.target.active);

    GLint prev_fbo = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    bool prev_scissor = glIsEnabled(GL_SCISSOR_TEST) != GL_FALSE;
    GLint prev_scissor_box[4] = {0};
    if (prev_scissor) glGetIntegerv(GL_SCISSOR_BOX, prev_scissor_box);

    render.target.active = t;
    render.target.prev_fbo = prev_fbo;
    render.target.prev_scissor = prev_scissor;
    memcpy(render.target.prev_scissor_box, prev_scissor_box, sizeof(prev_scissor_box));
    render.target.prev_view = engine_view_push((struct engine_view) {
        .area = t->area,
        .win = rect_dim(t->area),
        .viewport = t->viewport,
        .scale = t->scale,
    });

    GLuint draw_fbo = t->samples > 0 ? t->msaa.fbo : t->resolve.fbo;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw_fbo);
    glViewport(0, 0, (GLsizei) t->viewport.w, (GLsizei) t->viewport.h);

    glDisable(GL_SCISSOR_TEST);
    glClearColor(
            (float) clear.r / UINT8_MAX,
            (float) clear.g / UINT8_MAX,
            (float) clear.b / UINT8_MAX,
            (float) clear.a / UINT8_MAX);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
}

void render_target_end(void)
{
    struct render_target *t = render.target.active;
    assert(t);

    render_draw();

    if (t->samples > 0) {
        GLint prev_read = 0;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);

        glDisable(GL_SCISSOR_TEST);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, t->msaa.fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, t->resolve.fbo);
        glBlitFramebuffer(
                0, 0, (GLint) t->viewport.w, (GLint) t->viewport.h,
                0, 0, (GLint) t->viewport.w, (GLint) t->viewport.h,
                GL_COLOR_BUFFER_BIT, GL_NEAREST);

        glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) prev_read);
    }

    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint) render.target.prev_fbo);
    if (render.target.prev_scissor) {
        glScissor(
                render.target.prev_scissor_box[0],
                render.target.prev_scissor_box[1],
                render.target.prev_scissor_box[2],
                render.target.prev_scissor_box[3]);
        glEnable(GL_SCISSOR_TEST);
    }
    else glDisable(GL_SCISSOR_TEST);

    engine_view_pop(render.target.prev_view);
    struct dim prev_vp = render.target.prev_view.viewport;
    if (prev_vp.w > 0 && prev_vp.h > 0)
        glViewport(0, 0, (GLsizei) prev_vp.w, (GLsizei) prev_vp.h);

    render_reset_buffers();
    render.target = (typeof(render.target)) {0};
}

struct image render_target_read(const struct render_target *t)
{
    assert(t);
    assert(engine_has_gl());
    assert(render.target.active != t);

    if (t->viewport.w <= 0 || t->viewport.h <= 0)
        return (struct image) {0};

    struct image img = image_new((uint32_t) t->viewport.w, (uint32_t) t->viewport.h);
    if (image_is_nil(img)) return img;

    GLint prev_read = 0;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, t->resolve.fbo);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(
            0, 0, (GLsizei) t->viewport.w, (GLsizei) t->viewport.h,
            GL_RGBA, GL_UNSIGNED_BYTE, img.px);

    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint) prev_read);

    image_flip_y(&img);
    return img;
}

void render_target_draw(
        render_layer layer, const struct render_target *t,
        struct rgba tint, struct rect dst)
{
    assert(t);
    assert(render.target.active != t);
    render_tex(layer, render_target_tex(t), tint, dst, uv_fbo());
}
