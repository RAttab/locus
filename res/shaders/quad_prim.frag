#version 450 core

in vec2 v_local;
in vec2 v_uv;
in vec4 v_col0;
in vec4 v_col1;
flat in vec4 v_rect;
flat in vec4 v_aux0;
flat in vec4 v_aux1;
flat in uvec4 v_meta;

out vec4 fs_rgba;

vec3 srgb_to_linear(vec3 c)
{
    bvec3 lo = lessThanEqual(c, vec3(0.04045));
    return mix(pow((c + 0.055) / 1.055, vec3(2.4)), c / 12.92, lo);
}

vec4 unpack_srgb_premul(uint rgba_u)
{
    vec4 c = unpackUnorm4x8(rgba_u);
    return vec4(srgb_to_linear(c.rgb) * c.a, c.a);
}

float sd_box(vec2 p, vec2 b)
{
    vec2 q = abs(p) - b;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0));
}

float sd_round_box(vec2 p, vec2 b, float r)
{
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

void main()
{
    uint kind = v_meta.z;

    if (kind == 1u) {
        float r = min(v_aux0.x, min(v_rect.z, v_rect.w));
        float stroke_px = v_aux0.y;
        float d = sd_round_box(v_local, v_rect.zw, r);
        float outer_a = clamp(0.5 - d, 0.0, 1.0);

        vec4 col;
        if (stroke_px > 0.0 && v_col1.a > 0.0) {
            float border_t = clamp(0.5 + d + stroke_px, 0.0, 1.0);
            col = mix(v_col0, v_col1 + v_col0 * (1.0 - v_col1.a), border_t);
        }
        else {
            col = v_col0;
        }
        fs_rgba = col * outer_a;
        return;
    }

    if (kind == 2u) {
        float half_len = v_aux0.x;
        float half_w = v_aux0.y;
        uint cap = v_meta.w;

        float t = half_len > 0.0
            ? clamp((v_local.x + half_len) / (2.0 * half_len), 0.0, 1.0)
            : 0.0;
        vec4 col = mix(v_col0, v_col1, t);

        float d;
        if (cap == 0u) {
            d = length(vec2(max(abs(v_local.x) - half_len, 0.0), v_local.y)) - half_w;
        }
        else if (cap == 1u) {
            d = sd_box(v_local, vec2(half_len, half_w));
        }
        else {
            d = sd_box(v_local, vec2(half_len + half_w, half_w));
        }
        fs_rgba = col * clamp(0.5 - d, 0.0, 1.0);
        return;
    }

    if (kind == 3u) {
        float outer_r = v_rect.z;
        float inner_r = v_aux0.x;
        float stroke_px = v_aux0.y;
        float spread = v_aux0.z;
        float falloff = v_aux0.w;

        float r = length(v_local);
        float d = r - outer_r;
        if (inner_r > 0.0) d = max(d, inner_r - r);

        if (spread > 0.0) {
            vec2 pc = vec2(v_local.x, abs(v_local.y));
            vec2 c = vec2(cos(spread), sin(spread));
            float dw = length(pc - c * clamp(dot(pc, c), 0.0, outer_r))
                     * sign(c.x * pc.y - c.y * pc.x);
            d = max(d, dw);
        }

        vec4 col;
        if (falloff > 0.0) {
            float t = clamp(1.0 - r / max(outer_r, 1e-4), 0.0, 1.0);
            col = v_col0 * pow(t, falloff);
        }
        else {
            float t = clamp(r / max(outer_r, 1e-4), 0.0, 1.0);
            col = mix(v_col0, v_col1, t);
        }

        if (stroke_px > 0.0) {
            vec4 stroke_col = unpack_srgb_premul(v_meta.w);
            if (stroke_col.a > 0.0) {
                float border_t = clamp(0.5 + d + stroke_px, 0.0, 1.0);
                col = mix(col, stroke_col + col * (1.0 - stroke_col.a), border_t);
            }
        }
        fs_rgba = col * clamp(0.5 - d, 0.0, 1.0);
        return;
    }

    fs_rgba = vec4(0.0);
}
