/* mesh.c
   Rémi Attab (remi.attab@gmail.com), 04 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// mesh
// -----------------------------------------------------------------------------

// Projects mesh vertex positions into either rotated world-space repeating tile
// UVs (tile.w > 0 && tile.h > 0) or planar [0..1] mesh bounding-box UVs.
void mesh_uv(struct mesh *m, struct mesh_tile tile)
{
    if (!m || !m->verts.v || !m->verts.len) return;
    if (!f64_all_finite(tile.x, tile.y, tile.w, tile.h)) return;

    if (tile.w > 0.0 && tile.h > 0.0) {
        // Rotate world offset by -tile.angle so positive tile.angle rotates the
        // tiled pattern clockwise in top-down (+X right, +Y down) space.
        double angle = isfinite(tile.angle) ? (double) tile.angle : 0.0;
        double cos_a = cos(angle);
        double sin_a = sin(angle);

        for (size_t i = 0; i < m->verts.len; ++i) {
            struct mesh_vert *v = &m->verts.v[i];
            double dx = v->x - tile.x;
            double dy = v->y - tile.y;
            double lx =  dx * cos_a + dy * sin_a;
            double ly = -dx * sin_a + dy * cos_a;
            float u = (float) (lx / tile.w);
            float vv = (float) (ly / tile.h);
            v->u = isfinite(u) ? u : 0.0f;
            v->v = isfinite(vv) ? vv : 0.0f;
        }
        return;
    }

    bool any = false;
    struct bbox bb = bbox_from_pts_stride(
            &m->verts.v[0], sizeof(m->verts.v[0]), m->verts.len, &any);

    double span_x = any ? bbox_w(bb) : 0.0;
    double span_y = any ? bbox_h(bb) : 0.0;
    bool valid_x = (span_x > 0.0 && isfinite(span_x));
    bool valid_y = (span_y > 0.0 && isfinite(span_y));

    for (size_t i = 0; i < m->verts.len; ++i) {
        struct mesh_vert *v = &m->verts.v[i];
        float u = valid_x ? (float) ((v->x - bb.x0) / span_x) : 0.0f;
        float vv = valid_y ? (float) ((v->y - bb.y0) / span_y) : 0.0f;
        v->u = isfinite(u) ? u : 0.0f;
        v->v = isfinite(vv) ? vv : 0.0f;
    }
}
