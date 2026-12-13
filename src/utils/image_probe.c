/* image_probe.c
   Rémi Attab (remi.attab@gmail.com), 13 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// probe
// -----------------------------------------------------------------------------

static bool image_probe_png(const uint8_t *b, size_t len, struct image_info *out)
{
    // 8-byte PNG signature + 25-byte IHDR chunk (len + type + 13B data + CRC).
    struct mread r = mread_mem(b, len);
    uint32_t ihdr_len = 0, w = 0, h = 0;
    const uint8_t *ihdr_type = nullptr;
    if (!mread_skip(&r, 8) ||
        !mread_u32_be(&r, &ihdr_len) || ihdr_len != 13 ||
        !(ihdr_type = mread_ptr(&r, 4)) || memcmp(ihdr_type, "IHDR", 4) != 0 ||
        !mread_u32_be(&r, &w) || !mread_u32_be(&r, &h) ||
        !mread_skip(&r, 9))
        return false;
    if (!image_calc_bytes(w, h, nullptr)) return false;

    uint32_t chunk_len = 0;
    while (mread_u32_be(&r, &chunk_len)) {
        const uint8_t *type = mread_ptr(&r, 4);
        if (!type || (size_t) chunk_len > mread_rem(&r) ||
            mread_rem(&r) - chunk_len < 4)
            break;
        if (memcmp(type, "IDAT", 4) == 0 || memcmp(type, "IEND", 4) == 0) break;

        if (memcmp(type, "pHYs", 4) == 0 && chunk_len == 9) {
            uint32_t px = 0, py = 0;
            const uint8_t *unit = nullptr;
            if (mread_u32_be(&r, &px) && mread_u32_be(&r, &py) &&
                (unit = mread_ptr(&r, 1)) && *unit == PNG_RESOLUTION_METER) {
                out->dpi_x = image_ppm_to_dpi(px);
                out->dpi_y = image_ppm_to_dpi(py);
            }
            break;
        }
        if (!mread_skip(&r, (size_t) chunk_len + 4)) break;
    }

    out->format = image_format_png;
    out->w = w;
    out->h = h;
    return true;
}

static bool image_probe_webp(const uint8_t *b, size_t len, struct image_info *out)
{
    WebPBitstreamFeatures feat = {0};
    if (WebPGetFeatures(b, len, &feat) != VP8_STATUS_OK) return false;
    if (feat.width <= 0 || feat.height <= 0) return false;

    uint32_t w = (uint32_t) feat.width;
    uint32_t h = (uint32_t) feat.height;
    if (!image_calc_bytes(w, h, nullptr)) return false;

    out->format = image_format_webp;
    out->w = w;
    out->h = h;
    return true;
}

static bool image_probe_jpeg(const uint8_t *b, size_t len, struct image_info *out)
{
    tjhandle tj = tj3Init(TJINIT_DECOMPRESS);
    if (!tj) return false;

    bool ok = false;
    if (tj3Set(tj, TJPARAM_STOPONWARNING, 1) < 0 ||
        tj3DecompressHeader(tj, b, len) < 0)
        goto out;

    int w = tj3Get(tj, TJPARAM_JPEGWIDTH);
    int h = tj3Get(tj, TJPARAM_JPEGHEIGHT);
    if (w <= 0 || h <= 0 || !image_calc_bytes((uint32_t) w, (uint32_t) h, nullptr))
        goto out;

    image_jpeg_read_dpi(tj, &out->dpi_x, &out->dpi_y);

    out->format = image_format_jpeg;
    out->w = (uint32_t) w;
    out->h = (uint32_t) h;
    ok = true;

out:
    tj3Destroy(tj);
    return ok;
}

bool image_probe(const void *data, size_t len, struct image_info *out)
{
    if (!out) return false;
    *out = (struct image_info) {0};
    if (!data || !len) return false;

    bool ok = false;
    switch (image_detect_mem(data, len))
    {
    case image_format_png:  { ok = image_probe_png(data, len, out); break; }
    case image_format_webp: { ok = image_probe_webp(data, len, out); break; }
    case image_format_jpeg: { ok = image_probe_jpeg(data, len, out); break; }
    default: { break; }
    }

    if (!ok) *out = (struct image_info) {0};
    return ok;
}
