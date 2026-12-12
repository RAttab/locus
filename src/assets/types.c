/* types.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// id helpers
// -----------------------------------------------------------------------------

asset_id assets_uri_id(struct str uri)
{
    hash_val h = str_hash(uri);
    return h ? (asset_id) h : 1ULL;
}


// -----------------------------------------------------------------------------
// enum helpers
// -----------------------------------------------------------------------------

const char *asset_kind_str(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return "nil"; }
    case asset_kind_object: { return "object"; }
    case asset_kind_floor:  { return "floor"; }
    case asset_kind_path:   { return "path"; }
    case asset_kind_wall:   { return "wall"; }
    case asset_kind_portal: { return "portal"; }
    case asset_kind_light:  { return "light"; }
    default:                { return "?"; }
    }
}

const char *asset_kind_label(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return "All"; }
    case asset_kind_object: { return "Object"; }
    case asset_kind_floor:  { return "Floor"; }
    case asset_kind_path:   { return "Path"; }
    case asset_kind_wall:   { return "Wall"; }
    case asset_kind_portal: { return "Portal"; }
    case asset_kind_light:  { return "Light"; }
    default:                { return "?"; }
    }
}

enum asset_kind asset_kind_parse(struct str s)
{
    if (!s.len) return asset_kind_nil;
    for (enum asset_kind kind = 1; kind < asset_kind_len; ++kind) {
        if (str_eq_ci(s, make_str_cstr(asset_kind_str(kind))))
            return kind;
    }
    return asset_kind_nil;
}

const char *asset_link_kind_str(enum asset_link_kind kind)
{
    switch (kind)
    {
    case asset_link_nil:      { return "nil"; }
    case asset_link_wall_end: { return "wall_end"; }
    case asset_link_cave:     { return "cave"; }
    case asset_link_material: { return "material"; }
    default:                  { return "?"; }
    }
}
