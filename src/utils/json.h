/* json.h
   Rémi Attab (remi.attab@gmail.com), 12 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types & limits
// -----------------------------------------------------------------------------

constexpr size_t json_depth_max = 256;

typedef uint32_t json_node_t;
constexpr json_node_t json_node_nil = UINT32_MAX;

enum json_type : uint8_t
{
    json_nil = 0,
    json_null,
    json_bool,
    json_int,
    json_float,
    json_str,
    json_arr,
    json_obj,
    json_type_len,
};
static_assert(sizeof(enum json_type) == 1);

struct json_val
{
    enum json_type type;
    struct { uint32_t off, len; } key; // Non-zero when child of json_obj
    uint32_t first, last;      // Child range (json_arr / json_obj)
    uint32_t next;             // Next sibling in parent
    uint32_t len;              // Element/member count (arr/obj) or str byte len
    union
    {
        bool b;
        int64_t i;
        double f;
        uint32_t str_off;
    } v;
};

struct json_err
{
    bool ok;
    size_t row, col;
    char msg[128];
};

struct json_opts
{
    bool strict; // false (default): allow trailing commas; true: strict RFC 8259
    bool quiet;  // true: suppress stderr error logging (still populates doc->err)
};

struct json_doc
{
    arr(struct json_val) nodes;
    struct strbuf pool;
    json_node_t root;
    struct json_err err;
};


// -----------------------------------------------------------------------------
// parse, lifecycle, & format
// -----------------------------------------------------------------------------

[[nodiscard]] bool json_parse(struct str src, struct json_doc *out);
[[nodiscard]] bool json_parse_opts(
        struct str name, struct str src, struct json_opts opts, struct json_doc *out);
void json_free(struct json_doc *);

[[nodiscard]] static inline bool json_ok(const struct json_doc *doc)
{
    return doc && doc->err.ok && doc->root != json_node_nil;
}

[[nodiscard]] static inline json_node_t json_root(const struct json_doc *doc)
{
    return json_ok(doc) ? doc->root : json_node_nil;
}

void json_write(const struct json_doc *, json_node_t, struct strbuf *out);


// -----------------------------------------------------------------------------
// streaming writer
// -----------------------------------------------------------------------------

struct json_writer
{
    struct strbuf *out;
    uint32_t depth;
    bool pretty;
    bool expect_val;
    struct { bool is_obj, comma; } stack[json_depth_max];
};

void json_writer_init(struct json_writer *, struct strbuf *dst, bool pretty);
void json_w_obj_open(struct json_writer *);
void json_w_obj_close(struct json_writer *);
void json_w_arr_open(struct json_writer *);
void json_w_arr_close(struct json_writer *);
void json_w_key(struct json_writer *, struct str key);
static inline void json_w_key_cstr(struct json_writer *w, const char *key)
{
    json_w_key(w, make_str_cstr(key));
}

void json_w_null(struct json_writer *);
void json_w_bool(struct json_writer *, bool);
void json_w_i64(struct json_writer *, int64_t);
void json_w_u64(struct json_writer *, uint64_t);
void json_w_f64(struct json_writer *, double);
void json_w_str(struct json_writer *, struct str);

static inline void json_w_field_null(struct json_writer *w, const char *key)
{
    json_w_key_cstr(w, key);
    json_w_null(w);
}

static inline void json_w_field_bool(struct json_writer *w, const char *key, bool v)
{
    json_w_key_cstr(w, key);
    json_w_bool(w, v);
}

static inline void json_w_field_i64(struct json_writer *w, const char *key, int64_t v)
{
    json_w_key_cstr(w, key);
    json_w_i64(w, v);
}

static inline void json_w_field_u64(struct json_writer *w, const char *key, uint64_t v)
{
    json_w_key_cstr(w, key);
    json_w_u64(w, v);
}

static inline void json_w_field_f64(struct json_writer *w, const char *key, double v)
{
    json_w_key_cstr(w, key);
    json_w_f64(w, v);
}

static inline void json_w_field_str(struct json_writer *w, const char *key, struct str v)
{
    json_w_key_cstr(w, key);
    json_w_str(w, v);
}

static inline void json_w_field_cstr(struct json_writer *w, const char *key, const char *v)
{
    json_w_key_cstr(w, key);
    json_w_str(w, make_str_cstr(v));
}

static inline void json_w_field_obj_open(struct json_writer *w, const char *key)
{
    json_w_key_cstr(w, key);
    json_w_obj_open(w);
}

static inline void json_w_field_arr_open(struct json_writer *w, const char *key)
{
    json_w_key_cstr(w, key);
    json_w_arr_open(w);
}


// -----------------------------------------------------------------------------
// query
// -----------------------------------------------------------------------------

[[nodiscard]] enum json_type json_type(const struct json_doc *, json_node_t);
[[nodiscard]] size_t json_len(const struct json_doc *, json_node_t);

[[nodiscard]] json_node_t json_first(const struct json_doc *, json_node_t parent);
[[nodiscard]] json_node_t json_next(const struct json_doc *, json_node_t sibling);
[[nodiscard]] struct str json_key(const struct json_doc *, json_node_t member);

[[nodiscard]] json_node_t json_arr_at(const struct json_doc *, json_node_t arr, size_t idx);
[[nodiscard]] json_node_t json_obj_get(const struct json_doc *, json_node_t obj, struct str key);
[[nodiscard]] json_node_t json_obj_get_ci(const struct json_doc *, json_node_t obj, struct str key);

[[nodiscard]] bool json_as_bool(const struct json_doc *, json_node_t, bool *out);
[[nodiscard]] bool json_as_i64(const struct json_doc *, json_node_t, int64_t *out);
[[nodiscard]] bool json_as_u64(const struct json_doc *, json_node_t, uint64_t *out);
[[nodiscard]] bool json_as_f64(const struct json_doc *, json_node_t, double *out);
[[nodiscard]] bool json_as_str(const struct json_doc *, json_node_t, struct str *out);

[[nodiscard]] bool json_get_bool(
        const struct json_doc *, json_node_t obj, struct str key, bool *out);
[[nodiscard]] bool json_get_i64(
        const struct json_doc *, json_node_t obj, struct str key, int64_t *out);
[[nodiscard]] bool json_get_f64(
        const struct json_doc *, json_node_t obj, struct str key, double *out);
[[nodiscard]] bool json_get_str(
        const struct json_doc *, json_node_t obj, struct str key, struct str *out);

#define json_foreach(doc_, parent_, it_) \
    for (json_node_t it_ = json_first((doc_), (parent_)); \
         it_ != json_node_nil; it_ = json_next((doc_), it_))
