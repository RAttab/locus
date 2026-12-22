/* history.h
   Rémi Attab (remi.attab@gmail.com), 14 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// types & vtable
// -----------------------------------------------------------------------------

typedef uint64_t hist_id;
struct hist_tree;
constexpr hist_id hist_id_nil = 0;
constexpr size_t hist_default_max_bytes = 256ULL * 1024ULL * 1024ULL;
constexpr size_t hist_label_max = 128;

// Build a non-zero undo-coalescing key from a unique 32-bit namespace and local ID.
#define hist_ckey(ns, id) \
    ((((uint64_t) (uint32_t) (ns)) << 32) | ((uint64_t) (uint32_t) (id)))

struct hist_ops
{
    bool (*apply)(void *cmd, void *doc);
    bool (*revert)(void *cmd, void *doc);
    // Optional: merge `next` into `prev` in place; returns true if merged
    // (history then frees `next` via free()).
    bool (*coalesce)(void *prev, void *next);
    void (*free)(void *cmd);
    // Optional dynamic byte query; if nullptr, uses mem_bytes from push_opts.
    size_t (*size_bytes)(const void *cmd);
};

struct hist_push_opts
{
    struct str label;
    uint64_t coalesce_key; // 0 = never coalesce
    size_t mem_bytes;
    bool already_applied;  // true when interactive drag already mutated `doc`
};

struct hist_opts
{
    size_t max_bytes;      // 0 -> hist_default_max_bytes (SIZE_MAX -> unlimited)
    struct str root_label; // empty -> "Initial"
};

struct hist_bookmark
{
    hist_id node_id;
    struct str name;
};

struct hist_node_info
{
    hist_id id;
    hist_id parent;
    struct str label;
    uint64_t timestamp_ns;
    size_t mem_bytes;
    uint32_t depth;
    uint32_t bookmarks;

    struct { hist_id active; uint32_t count; } children;
    struct { bool root, current, saved; } is;
};


// -----------------------------------------------------------------------------
// tree lifecycle & commands
// -----------------------------------------------------------------------------

void hist_free(struct hist_tree *);
locus_alloc(hist_free) struct hist_tree *hist_alloc(struct hist_opts);
void hist_clear(struct hist_tree *, struct str root_label);
void hist_set_max_bytes(struct hist_tree *, size_t max_bytes);

// Pushes `cmd` onto current (or active transaction). Takes ownership of `cmd`:
// frees `cmd` immediately if apply fails or when absorbed by coalesce.
// Coalescing is blocked if tx open, current==root, current has children (branched),
// current has bookmarks, or current==saved_node_id.
[[nodiscard]] hist_id hist_push(
        struct hist_tree *, void *doc,
        const struct hist_ops *, void *cmd, struct hist_push_opts);
void hist_coalesce_break(struct hist_tree *);

// Nestable transactions; outermost tx_end commits non-empty commands as 1 node.
void hist_tx_begin(struct hist_tree *, struct str label);
[[nodiscard]] hist_id hist_tx_end(struct hist_tree *, uint64_t coalesce_key);
void hist_tx_abort(struct hist_tree *, void *doc);
[[nodiscard]] bool hist_in_tx(const struct hist_tree *);


// -----------------------------------------------------------------------------
// navigation, dirty state & bookmarks
// -----------------------------------------------------------------------------

[[nodiscard]] bool hist_can_undo(const struct hist_tree *);
[[nodiscard]] bool hist_can_redo(const struct hist_tree *);
[[nodiscard]] bool hist_undo(struct hist_tree *, void *doc);
[[nodiscard]] bool hist_redo(struct hist_tree *, void *doc);

// Arbitrary LCA jump across branches, updating active_child memory along spine.
[[nodiscard]] bool hist_jump(struct hist_tree *, void *doc, hist_id target);

void hist_mark_saved(struct hist_tree *);
void hist_clear_saved(struct hist_tree *);
[[nodiscard]] bool hist_is_dirty(const struct hist_tree *);

[[nodiscard]] bool hist_bookmark_set(struct hist_tree *, hist_id node, struct str name);
bool hist_bookmark_del(struct hist_tree *, struct str name);
[[nodiscard]] bool hist_bookmark_jump(struct hist_tree *, void *doc, struct str name);
[[nodiscard]] size_t hist_bookmark_count(const struct hist_tree *);
[[nodiscard]] bool hist_bookmark_at(
        const struct hist_tree *, size_t ix, struct hist_bookmark *out);


// -----------------------------------------------------------------------------
// inspection & validation
// -----------------------------------------------------------------------------

[[nodiscard]] hist_id hist_root(const struct hist_tree *);
[[nodiscard]] hist_id hist_current(const struct hist_tree *);
[[nodiscard]] hist_id hist_saved(const struct hist_tree *);
[[nodiscard]] size_t hist_count(const struct hist_tree *);
[[nodiscard]] size_t hist_total_bytes(const struct hist_tree *);

[[nodiscard]] bool hist_node_info(
        const struct hist_tree *, hist_id, struct hist_node_info *out);
size_t hist_children(
        const struct hist_tree *, hist_id, hist_id *out, size_t cap);

[[nodiscard]] bool hist_validate(const struct hist_tree *);
