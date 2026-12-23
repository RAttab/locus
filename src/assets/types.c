/* types.c
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/


// -----------------------------------------------------------------------------
// id helpers
// -----------------------------------------------------------------------------

asset_id assets_uri_id(struct str uri)
{
    return (asset_id) str_hash_key(uri);
}


// -----------------------------------------------------------------------------
// enum helpers
// -----------------------------------------------------------------------------

struct str asset_kind_str(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return str_lit("nil"); }
    case asset_kind_object: { return str_lit("object"); }
    case asset_kind_floor:  { return str_lit("floor"); }
    case asset_kind_path:   { return str_lit("path"); }
    case asset_kind_wall:   { return str_lit("wall"); }
    case asset_kind_portal: { return str_lit("portal"); }
    case asset_kind_light:  { return str_lit("light"); }
    case asset_kind_prefab: { return str_lit("prefab"); }
    default:                { return str_lit("?"); }
    }
}

struct str asset_kind_label(enum asset_kind kind)
{
    switch (kind)
    {
    case asset_kind_nil:    { return str_lit("All"); }
    case asset_kind_object: { return str_lit("Object"); }
    case asset_kind_floor:  { return str_lit("Floor"); }
    case asset_kind_path:   { return str_lit("Path"); }
    case asset_kind_wall:   { return str_lit("Wall"); }
    case asset_kind_portal: { return str_lit("Portal"); }
    case asset_kind_light:  { return str_lit("Light"); }
    case asset_kind_prefab: { return str_lit("Prefab"); }
    default:                { return str_lit("?"); }
    }
}

enum asset_kind asset_kind_parse(struct str s)
{
    if (!s.len) return asset_kind_nil;
    for (enum asset_kind kind = 1; kind < asset_kind_len; ++kind) {
        if (str_eq_ci(s, asset_kind_str(kind)))
            return kind;
    }
    return asset_kind_nil;
}

struct str asset_link_kind_str(enum asset_link_kind kind)
{
    switch (kind)
    {
    case asset_link_nil:      { return str_lit("nil"); }
    case asset_link_wall_end: { return str_lit("wall_end"); }
    case asset_link_cave:     { return str_lit("cave"); }
    case asset_link_material: { return str_lit("material"); }
    default:                  { return str_lit("?"); }
    }
}
