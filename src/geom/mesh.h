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
    float q;           // projective v/edge weight when mesh.proj_v (0 = taper tip, 1 = full)
    struct rgba color; // rgba_nil() -> inherit draw opts.color
};

static_assert(sizeof(struct mesh_vert) == 40);

struct mesh
{
    arr(struct mesh_vert) verts;
    arr(uint32_t) elems;
    bool edge_aa;
    bool proj_v;       // GPU divides v and edge by q (exact tapered ribbon UVs)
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
    m->proj_v = false;
}

static inline void mesh_clear(struct mesh *m)
{
    if (!m) return;
    arr_clear(&m->verts);
    arr_clear(&m->elems);
    m->edge_aa = false;
    m->proj_v = false;
}

void mesh_uv(struct mesh *, struct mesh_tile);
