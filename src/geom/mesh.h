/* mesh.h
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// mesh
// -----------------------------------------------------------------------------

struct mesh_vert
{
    double x, y;
    float u, v;
    float edge;        // [-1..+1] ribbon rail for fwidth AA; 0 for polygon fill
    struct rgba color; // rgba_nil() -> inherit draw opts.color
};

static_assert(sizeof(struct mesh_vert) == 32);

struct mesh
{
    arr(struct mesh_vert) verts;
    arr(uint32_t) elems;
    bool edge_aa;
};

struct mesh_tile
{
    double x, y, w, h; // w <= 0 || h <= 0 -> planar [0..1] mesh bbox fit
    float angle;
};

static inline struct pt mesh_vert_pt(struct mesh_vert v)
{
    return make_pt(v.x, v.y);
}

static inline void mesh_free(struct mesh *m)
{
    if (!m) return;
    arr_free(&m->verts);
    arr_free(&m->elems);
    m->edge_aa = false;
}

static inline void mesh_clear(struct mesh *m)
{
    if (!m) return;
    arr_clear(&m->verts);
    arr_clear(&m->elems);
    m->edge_aa = false;
}

void mesh_uv(struct mesh *, struct mesh_tile);
