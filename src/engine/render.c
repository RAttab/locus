/* render.c
   Remi Attab (remi.attab@gmail.com), 01 Oct 2023
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// buffer
// -----------------------------------------------------------------------------

constexpr render_layer render_layer_cap = 32;
constexpr size_t render_clip_cap = 16;

struct [[gnu::packed]] vertex_prim { float pos[4]; float fg[4]; };
struct [[gnu::packed]] vertex_tex  { float pos[4]; float fg[4]; float tex[2]; };
struct [[gnu::packed]] vertex_font
{
    float pos[4];
    float uv[2];
    float fg[4];
    float halo[4];
    float sdf[2];
};

union vertex_ptr
{
    void *raw;
    struct vertex_prim *prim;
    struct vertex_tex *tex;
    struct vertex_font *font;
};


struct render_buffer
{
    enum render_type type;

    GLuint vao, vbo, ebo, shader, texture;

    size_t vlen, vcap, vertex_len;
    union vertex_ptr v;

    size_t elen, ecap;
    uint32_t *e;
};

static void render_vao_font(struct render_buffer *buffer)
{
    struct vertex_font *verts = buffer->v.font;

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

static void render_buffer_init(
        struct render_buffer *buffer, enum render_type type)
{
    if (likely(buffer->type == type)) return;

    assert(!buffer->type);
    buffer->type = type;

    switch (type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: {
        buffer->vertex_len = sizeof(struct vertex_prim);
        break;
    }

    case render_type_font: {
        buffer->vertex_len = sizeof(struct vertex_font);
        break;
    }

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

        struct vertex_prim *verts = buffer->v.prim;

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

    mem_free(buffer->e);
    mem_free(buffer->v.raw);

    if (engine_has_gl()) {
        glDeleteBuffers(1, &buffer->ebo);
        glDeleteBuffers(1, &buffer->vbo);
        glDeleteVertexArrays(1, &buffer->vao);
    }

    *buffer = (struct render_buffer) {0};
}

static void render_buffer_reserve_vertex(struct render_buffer *buffer, size_t len)
{
    if (likely(buffer->vlen + len <= buffer->vcap)) return;

    size_t old = buffer->vcap;
    if (!buffer->vcap) buffer->vcap = 128;
    while (buffer->vcap < buffer->vlen + len) buffer->vcap *= 2;

    buffer->v.raw = mem_array_realloc(buffer->v.raw, buffer->vertex_len, old, buffer->vcap);
}

static union vertex_ptr render_buffer_push_vertex(struct render_buffer *buffer)
{
    assert(buffer->type);
    assert(buffer->vlen < buffer->vcap);

    union vertex_ptr ptr = {0};
    switch (buffer->type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: { ptr.prim = buffer->v.prim + buffer->vlen; break; }
    case render_type_font: { ptr.font = buffer->v.font + buffer->vlen; break; }
    default: { assert(false); }
    }

    buffer->vlen++;
    return ptr;
}

static void render_buffer_reserve_index(struct render_buffer *buffer, size_t len)
{
    if (likely(buffer->elen + len <= buffer->ecap)) return;

    size_t old = buffer->ecap;
    if (!buffer->ecap) buffer->ecap = 128;
    while (buffer->ecap < buffer->elen + len) buffer->ecap *= 2;

    buffer->e = mem_array_realloc_t(buffer->e, old, buffer->ecap);
}

static void render_buffer_push_index(
        struct render_buffer *buffer, union vertex_ptr ptr)
{
    assert(buffer->type);
    assert(buffer->elen < buffer->ecap);

    assert(ptr.raw >= buffer->v.raw);
    assert(ptr.raw < buffer->v.raw + buffer->vlen * buffer->vertex_len);

    ptrdiff_t index = 0;
    switch (buffer->type)
    {
    case render_type_prim_line:
    case render_type_prim_tri: { index = ptr.prim - buffer->v.prim; break; }
    case render_type_font: { index = ptr.font - buffer->v.font; break; }
    default: { assert(false); }
    }

    assert(index >= 0 && index < UINT32_MAX);
    buffer->e[buffer->elen] = index;

    assert(buffer->elen < UINT32_MAX);
    buffer->elen++;
}

static void render_buffer_clear(struct render_buffer *buffer)
{
    buffer->vlen = buffer->elen = 0;
}

static void render_buffer_draw(struct render_buffer *buffer)
{
    if (!engine_has_gl()) return;
    if (!buffer->type || !buffer->vlen) return;

    glBindVertexArray(buffer->vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer->vbo);
    glBufferData(GL_ARRAY_BUFFER, buffer->vlen * buffer->vertex_len, buffer->v.raw, GL_DYNAMIC_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, buffer->elen * sizeof(*buffer->e), buffer->e, GL_DYNAMIC_DRAW);

    GLenum draw = GL_TRIANGLES, texture = 0;
    switch (buffer->type)
    {
    case render_type_prim_line: { draw = GL_LINES; break; }
    case render_type_font: { texture = GL_TEXTURE_2D; break; }
    default: { break; }
    }

    glUseProgram(buffer->shader);
    if (texture) glBindTexture(texture, buffer->texture);

    glDrawElements(draw, buffer->elen, GL_UNSIGNED_INT, 0);
    static_assert(sizeof(*buffer->e) == 4); // You need to adjust the type above

    if (texture) glBindTexture(texture, 0);
    glUseProgram(0);

    glBindVertexArray(0);
}


// -----------------------------------------------------------------------------
// render
// -----------------------------------------------------------------------------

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

    struct render_buffer buffer[render_layer_cap][render_type_len];
} render;


static void render_init(void)
{
    if (!engine_has_gl()) return;

    glEnable(GL_MULTISAMPLE);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
}

static void render_close(void)
{
    for (render_layer layer = 0; layer < render_layer_cap; ++layer)
        for (enum render_type type = 0; type < render_type_len; ++type)
            render_buffer_close(&render.buffer[layer][type]);

    render.layers = (typeof(render.layers)) {0};
    render.clip = (typeof(render.clip)) {0};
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

static bool render_clip_active(struct rect *out)
{
    if (!render.clip.len) return false;
    *out = render.clip.stack[render.clip.len - 1];
    return true;
}

void render_clear(void)
{
    if (engine_has_gl())
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    for (render_layer layer = 0; layer < render.layers.max; ++layer)
        for (enum render_type type = 0; type < render_type_len; ++type)
            render_buffer_clear(&render.buffer[layer][type]);

    render.layers.top = render.layers.max = render.layers.len = 0;
    render.clip.len = 0;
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

    if (engine_has_gl())
        glfwSwapBuffers(engine_window());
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

// We do our projection math with doubles because some of the coordinate systems
// won't fit in floats leading to inaccurate results. Once everything's been
// normalized to the [-1, +1] range, we can truncate to float without any
// signifcant loss of precision.
static inline float render_project_ndc(double v, double o, double n)
{
    return (float) ((((v - o) * 2.0) / n) - 1.0);
}

#define render_project_pos_f(layer, px, py, area)                       \
    {                                                                   \
        render_project_ndc((px), (area).x, (area).w),                   \
        -render_project_ndc((py), (area).y, (area).h),                  \
        (float) (-(((double) (layer)) / render_layer_cap / 2.0)),       \
        1.0f,                                                           \
    }

#define render_project_pos(layer, pos, area)                \
    render_project_pos_f((layer), (pos).x, (pos).y, (area))

#define render_project_rgba(rgba)               \
    {                                           \
        ((float) rgba.r) / UINT8_MAX,           \
        ((float) rgba.g) / UINT8_MAX,           \
        ((float) rgba.b) / UINT8_MAX,           \
        ((float) rgba.a) / UINT8_MAX,           \
    }

void render_line(
        render_layer layer, struct rgba fg, struct line line)
{
    render_line_a(layer, fg, line, engine_area());
}

void render_line_a(
        render_layer layer, struct rgba fg, struct line line, struct rect area)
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

    union vertex_ptr va = render_buffer_push_vertex(buffer);
    *va.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, a, area),
        .fg = render_project_rgba(a_fg),
    };

    union vertex_ptr vb = render_buffer_push_vertex(buffer);
    *vb.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, b, area),
        .fg = render_project_rgba(b_fg),
    };

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
}

void render_triangle(
        render_layer layer, struct rgba fg, struct triangle tri)
{
    render_triangle_a(layer, fg, tri, engine_area());
}

void render_triangle_a(
        render_layer layer, struct rgba fg, struct triangle tri, struct rect area)
{
    struct render_buffer *buffer = render_buffer(layer, render_type_prim_tri);
    render_buffer_reserve_vertex(buffer, 3);
    render_buffer_reserve_index(buffer, 3);

    union vertex_ptr va = render_buffer_push_vertex(buffer);
    *va.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, tri.a, area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vb = render_buffer_push_vertex(buffer);
    *vb.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, tri.b, area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vc = render_buffer_push_vertex(buffer);
    *vc.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, tri.c, area),
        .fg = render_project_rgba(fg),
    };

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vc);
}


void render_rect_line(
        render_layer layer, struct rgba fg, struct rect r)
{
    render_rect_line_a(layer, fg, r, engine_area());
}

void render_rect_line_a(
        render_layer layer, struct rgba fg, struct rect r, struct rect area)
{
    struct render_buffer *buffer = render_buffer(layer, render_type_prim_line);
    render_buffer_reserve_vertex(buffer, 4);
    render_buffer_reserve_index(buffer, 8);

    union vertex_ptr va = render_buffer_push_vertex(buffer);
    *va.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x, r.y), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vb = render_buffer_push_vertex(buffer);
    *vb.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x + r.w, r.y), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vc = render_buffer_push_vertex(buffer);
    *vc.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x + r.w, r.y + r.h), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vd = render_buffer_push_vertex(buffer);
    *vd.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x, r.y + r.h), area),
        .fg = render_project_rgba(fg),
    };

    render_buffer_push_index(buffer, va);
    render_buffer_push_index(buffer, vb);

    render_buffer_push_index(buffer, vb);
    render_buffer_push_index(buffer, vc);

    render_buffer_push_index(buffer, vc);
    render_buffer_push_index(buffer, vd);

    render_buffer_push_index(buffer, vd);
    render_buffer_push_index(buffer, va);
}

void render_rect_fill(
        render_layer layer, struct rgba fg, struct rect r)
{
    render_rect_fill_a(layer, fg, r, engine_area());
}

void render_rect_fill_a(
        render_layer layer, struct rgba fg, struct rect r, struct rect area)
{
    struct rect clip = {0};
    if (render_clip_active(&clip)) {
        unit x0 = locus_max(r.x, clip.x);
        unit y0 = locus_max(r.y, clip.y);
        unit x1 = locus_min(r.x + r.w, clip.x + clip.w);
        unit y1 = locus_min(r.y + r.h, clip.y + clip.h);
        if (x0 >= x1 || y0 >= y1) return;
        r = make_rect(x0, y0, x1 - x0, y1 - y0);
    }
    if (r.w <= 0 || r.h <= 0) return;

    struct render_buffer *buffer = render_buffer(layer, render_type_prim_tri);
    render_buffer_reserve_vertex(buffer, 4);
    render_buffer_reserve_index(buffer, 6);

    union vertex_ptr va = render_buffer_push_vertex(buffer);
    *va.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x, r.y), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vb = render_buffer_push_vertex(buffer);
    *vb.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x + r.w, r.y), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vc = render_buffer_push_vertex(buffer);
    *vc.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x, r.y + r.h), area),
        .fg = render_project_rgba(fg),
    };

    union vertex_ptr vd = render_buffer_push_vertex(buffer);
    *vd.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, make_pos(r.x + r.w, r.y + r.h), area),
        .fg = render_project_rgba(fg),
    };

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

    const float c[4] = render_project_rgba(fg);

    union vertex_ptr vp[vn + 1];
    for (size_t i = 0; i < vn; ++i) {
        struct pos p = {
            .x = pos.x + (unit) (radius * cos(i * ar)),
            .y = pos.y + (unit) (radius * sin(i * ar)),
        };

        union vertex_ptr *v = vp + i;
        *v = render_buffer_push_vertex(buffer);

        *v->prim = (struct vertex_prim) {
            .pos = render_project_pos(layer, p, area),
            .fg = { c[0], c[1], c[2], c[3] },
        };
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

    union vertex_ptr vx = render_buffer_push_vertex(buffer);
    *vx.prim = (struct vertex_prim) {
        .pos = render_project_pos(layer, pos, area),
        .fg = render_project_rgba(center),
    };

    const float e[4] = render_project_rgba(edge);

    union vertex_ptr vp[vn + 1];
    for (size_t i = 0; i < vn; ++i) {
        struct pos p = {
            .x = pos.x + (unit) (radius * cos(i * ar)),
            .y = pos.y + (unit) (radius * sin(i * ar)),
        };

        union vertex_ptr *v = vp + i;
        *v = render_buffer_push_vertex(buffer);

        *v->prim = (struct vertex_prim) {
            .pos = render_project_pos(layer, p, area),
            .fg = { e[0], e[1], e[2], e[3] },
        };
    }

    vp[vn] = vp[0];
    for (size_t i = 0; i < vn; ++i) {
        render_buffer_push_index(buffer, vx);
        render_buffer_push_index(buffer, vp[i]);
        render_buffer_push_index(buffer, vp[i + 1]);
    }
}

static void render_text_push_quad(
        struct render_buffer *buffer,
        render_layer layer, struct rect area,
        bool has_clip, struct rect clip,
        double gx0, double gy0, double gx1, double gy1,
        float u0, float v0, float u1, float v1,
        struct rgba fg, struct rgba halo,
        float sdf_mode, float halo_dist)
{
    double gw = gx1 - gx0;
    double gh = gy1 - gy0;
    if (gw <= 0.0 || gh <= 0.0) return;

    if (has_clip) {
        double cx0 = (double) clip.x;
        double cy0 = (double) clip.y;
        double cx1 = (double) (clip.x + clip.w);
        double cy1 = (double) (clip.y + clip.h);

        double nx0 = locus_max(gx0, cx0);
        double ny0 = locus_max(gy0, cy0);
        double nx1 = locus_min(gx1, cx1);
        double ny1 = locus_min(gy1, cy1);
        if (nx0 >= nx1 || ny0 >= ny1) return;

        float tu0 = u0 + (float) (((nx0 - gx0) / gw) * (double) (u1 - u0));
        float tv0 = v0 + (float) (((ny0 - gy0) / gh) * (double) (v1 - v0));
        float tu1 = u0 + (float) (((nx1 - gx0) / gw) * (double) (u1 - u0));
        float tv1 = v0 + (float) (((ny1 - gy0) / gh) * (double) (v1 - v0));

        gx0 = nx0; gy0 = ny0; gx1 = nx1; gy1 = ny1;
        u0 = tu0; v0 = tv0; u1 = tu1; v1 = tv1;
    }

    union vertex_ptr va = render_buffer_push_vertex(buffer);
    *va.font = (struct vertex_font) {
        .pos = render_project_pos_f(layer, gx0, gy0, area),
        .uv = { u0, v0 },
        .fg = render_project_rgba(fg),
        .halo = render_project_rgba(halo),
        .sdf = { sdf_mode, halo_dist },
    };

    union vertex_ptr vb = render_buffer_push_vertex(buffer);
    *vb.font = (struct vertex_font) {
        .pos = render_project_pos_f(layer, gx1, gy0, area),
        .uv = { u1, v0 },
        .fg = render_project_rgba(fg),
        .halo = render_project_rgba(halo),
        .sdf = { sdf_mode, halo_dist },
    };

    union vertex_ptr vc = render_buffer_push_vertex(buffer);
    *vc.font = (struct vertex_font) {
        .pos = render_project_pos_f(layer, gx0, gy1, area),
        .uv = { u0, v1 },
        .fg = render_project_rgba(fg),
        .halo = render_project_rgba(halo),
        .sdf = { sdf_mode, halo_dist },
    };

    union vertex_ptr vd = render_buffer_push_vertex(buffer);
    *vd.font = (struct vertex_font) {
        .pos = render_project_pos_f(layer, gx1, gy1, area),
        .uv = { u1, v1 },
        .fg = render_project_rgba(fg),
        .halo = render_project_rgba(halo),
        .sdf = { sdf_mode, halo_dist },
    };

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

    struct rect clip = {0};
    bool has_clip = render_clip_active(&clip);

    struct font_metrics m = font_metrics(spec);
    float sdf_mode = spec.mode == font_mode_sdf ? 1.0f : 0.0f;
    float halo_dist = 0.0f;
    if (spec.mode == font_mode_sdf && !rgba_is_nil(halo) && halo_px > 0.0f) {
        float sdf_halo_px = halo_px * ((float) font_sdf_px / (float) locus_max(spec.px, (uint16_t) 1));
        halo_dist = locus_bound(sdf_halo_px / 16.0f, 0.0f, 0.45f);
    }

    const char *it = text.str;
    const char *end = text.str + text.len;

    if (fonts.test_mode) {
        double pen_x = (double) pos.x;
        double pen_y = (double) pos.y;
        uint32_t prev_cp = 0;
        bool has_prev = false;

        while (it < end) {
            uint32_t cp = font_utf8_next(&it, end);
            if (cp == '\n') {
                pen_x = (double) pos.x;
                pen_y += (double) m.line_h;
                has_prev = false;
                continue;
            }
            if (cp < 0x20) continue;

            if (has_prev) pen_x += fonts_kern(spec, prev_cp, 0, cp, 0);
            double adv = fonts_test_advance(m, cp);

            if (cp != ' ') {
                render_text_push_quad(
                        buffer, layer, area, has_clip, clip,
                        pen_x, pen_y, pen_x + adv, pen_y + (double) m.line_h,
                        0.0f, 0.0f, 0.0f, 0.0f,
                        fg, halo, sdf_mode, halo_dist);
            }

            pen_x += adv;
            prev_cp = cp;
            has_prev = true;
        }
        return;
    }

    struct engine_scale scale = fonts_scale();
    double sdf_scale = spec.mode == font_mode_sdf
        ? ((double) spec.px / (double) font_sdf_px)
        : 1.0;

    double pen_x = (double) pos.x;
    double baseline_y = (double) pos.y + (double) m.ascent;
    uint32_t prev_cp = 0, prev_gid = 0;
    bool has_prev = false;

    while (it < end) {
        uint32_t cp = font_utf8_next(&it, end);
        if (cp == '\n') {
            pen_x = (double) pos.x;
            baseline_y += (double) m.line_h;
            has_prev = false;
            continue;
        }
        if (cp < 0x20) continue;

        struct font_glyph g = fonts_glyph(spec, cp);
        if (has_prev) pen_x += fonts_kern(spec, prev_cp, prev_gid, cp, g.gid);

        if (g.bmp_w > 0 && g.bmp_h > 0) {
            double gx0 = 0.0, gy0 = 0.0, gx1 = 0.0, gy1 = 0.0;
            if (spec.mode == font_mode_raster) {
                double snap_x = round(pen_x * (double) scale.x) / (double) scale.x;
                double snap_y = round(baseline_y * (double) scale.y) / (double) scale.y;
                gx0 = snap_x + ((double) g.bearing_x / (double) scale.x);
                gy0 = snap_y - ((double) g.bearing_y / (double) scale.y);
                gx1 = gx0 + ((double) g.bmp_w / (double) scale.x);
                gy1 = gy0 + ((double) g.bmp_h / (double) scale.y);
            }
            else {
                gx0 = pen_x + ((double) g.bearing_x * sdf_scale);
                gy0 = baseline_y - ((double) g.bearing_y * sdf_scale);
                gx1 = gx0 + ((double) g.bmp_w * sdf_scale);
                gy1 = gy0 + ((double) g.bmp_h * sdf_scale);
            }

            render_text_push_quad(
                    buffer, layer, area, has_clip, clip,
                    gx0, gy0, gx1, gy1,
                    g.u0, g.v0, g.u1, g.v1,
                    fg, halo, sdf_mode, halo_dist);
        }

        pen_x += (double) g.advance * sdf_scale;
        prev_cp = cp;
        prev_gid = g.gid;
        has_prev = true;
    }
}


// -----------------------------------------------------------------------------
// test hooks
// -----------------------------------------------------------------------------

render_layer render_test_layer_top(void)
{
    return render.layers.top;
}

size_t render_test_layer_depth(void)
{
    return render.layers.len;
}

bool render_test_clip(struct rect *out)
{
    return render_clip_active(out);
}

size_t render_test_clip_depth(void)
{
    return render.clip.len;
}

size_t render_test_vtx_len(render_layer layer, enum render_type type)
{
    assert(layer < render_layer_cap);
    assert(type > render_type_nil && type < render_type_len);
    return render.buffer[layer][type].vlen;
}

size_t render_test_idx_len(render_layer layer, enum render_type type)
{
    assert(layer < render_layer_cap);
    assert(type > render_type_nil && type < render_type_len);
    return render.buffer[layer][type].elen;
}

bool render_test_prim_vtx(
        render_layer layer, enum render_type type, size_t idx,
        float pos[4], float fg[4])
{
    assert(layer < render_layer_cap);
    assert(type == render_type_prim_line || type == render_type_prim_tri);
    const struct render_buffer *buffer = &render.buffer[layer][type];
    if (idx >= buffer->vlen) return false;

    const struct vertex_prim *v = &buffer->v.prim[idx];
    if (pos) memcpy(pos, v->pos, sizeof(v->pos));
    if (fg) memcpy(fg, v->fg, sizeof(v->fg));
    return true;
}

bool render_test_font_vtx(
        render_layer layer, size_t idx,
        float pos[4], float uv[2], float fg[4], float halo[4], float sdf[2])
{
    assert(layer < render_layer_cap);
    const struct render_buffer *buffer = &render.buffer[layer][render_type_font];
    if (idx >= buffer->vlen) return false;

    const struct vertex_font *v = &buffer->v.font[idx];
    if (pos) memcpy(pos, v->pos, sizeof(v->pos));
    if (uv) memcpy(uv, v->uv, sizeof(v->uv));
    if (fg) memcpy(fg, v->fg, sizeof(v->fg));
    if (halo) memcpy(halo, v->halo, sizeof(v->halo));
    if (sdf) memcpy(sdf, v->sdf, sizeof(v->sdf));
    return true;
}
