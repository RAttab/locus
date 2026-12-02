# Module: `utils`

General-purpose containers, memory-mapped persistence, S-expression configs,
strings, hashing, RNG, and Linux system wrappers (depends only on `common`).

> [`utils.h`](utils.h) is the centralized umbrella header exposing `common.h` and
> all active `utils/*.h` headers in topological order (`qtree.h` is excluded).
> [`utils.c`](utils.c) compiles all active `.c` implementations as one unity
> translation unit.

## Component Map

### Containers & Memory

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/arr.h`](utils/arr.h) / [`.c`](utils/arr.c) | Type-safe generic dynamic array `arr(T)` (`{ v, len, cap }`, `{0}` is valid empty). `arr_reserve()` allocates exact initial capacity; `arr_grow()` / `arr_add()` / `arr_push()` / `arr_append()` grow geometrically from `arr_init_cap` (`8`) and zero-initialize newly allocated capacity; `arr_clear()` keeps `cap`; `arr_free()` / `arr_cleanup()` (`locus_cleanup`-ready) free and reset to `{0}`. `arr_push()` is self-push safe and `arr_append()` asserts non-aliasing (`arr_raw_aliases()`). |
| [`utils/vec.h`](utils/vec.h), [`utils/vecx.h`](utils/vecx.h) | Typed dynamic arrays `vec16`, `vec32`, `vec64` (`{ len, cap, vals[] }`). `nullptr` is valid empty; `vec*_alloc()` / `vec*_clone()` allocate/copy, and `vec*_append()` / `grow()` (`[[nodiscard]]`) may reallocate and **must** have their return value reassigned. Includes `eq`, `sort`, `sort_fn`. |
| [`utils/ring.h`](utils/ring.h), [`utils/ringx.h`](utils/ringx.h) | Power-of-two FIFO ring buffers `ring16`, `ring32`, `ring64` (`max cap = UINT16_MAX`) with `ring*_alloc()`, monotonically wrapping 32-bit `head`/`tail` cursors, full binary `save`/`load`, and `ring_ack` incremental `save_delta`/`load_delta`. |
| [`utils/htable.h`](utils/htable.h) / [`.c`](utils/htable.c) | Open-addressed `uint64_t -> uint64_t` hash table (`8`-slot linear probe window, PCG hash). **Key `0` is reserved as empty (`assert(key)`)**. Value struct `{ len, cap, table }`; free with `htable_free()`. |
| [`utils/hset.h`](utils/hset.h) / [`.c`](utils/hset.c) | Intrusive FAM open-addressed `uint64_t` set (`8`-slot probe window). **Key `0` is reserved (`assert(key)`)**; `nullptr` is valid empty; allocate via `hset_alloc()` / `hset_from(...)`, copy via `hset_clone()`, free via `hset_free()`. `hset_put()` returns new pointer on resize. Supports `eq`, `diff`, `union`, `intersect`. |
| [`utils/bits.h`](utils/bits.h) / [`.c`](utils/bits.c) | Bitset with small-buffer optimization (`len <= 64` stored inline in `bits->bits`, `> 64` heap-allocated); `bits_init()` / `bits_free()` (resets to `{0}`), `bits_clear()`, `bits_copy()`, `u64_pop`/`clz`/`ctz`/`log2`, saturating adds, and `save`/`hash` support. |
| [`utils/heap.h`](utils/heap.h) / [`.c`](utils/heap.c) | Anonymous `mmap`/`mremap` slab allocator for 8 size classes (`8, 16, ..., 64` bytes). Returns stable 32-bit byte offsets (`heap_ix`) that survive `mremap` relocation and serialize directly via `heap_save()`/`heap_load()`. |
| [`utils/qtree.h`](utils/qtree.h) / [`.c`](utils/qtree.c) | *Uncompiled draft* of a 64-byte-node cache-aligned spatial quadtree keyed by `struct coord` (not included in `src/utils.h` / `src/utils.c`; needs repair—see [`docs/todo.md`](../docs/todo.md)). |

### Persistence & Configuration

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/save.h`](utils/save.h), [`utils/save.c`](utils/save.c), [`utils/save_mem.c`](utils/save_mem.c), [`utils/save_file.c`](utils/save_file.c) | Unified binary stream `struct save` framed by `enum save_magic` byte sentinels and optional per-magic byte profiler (`save_prof`). Backends: **`save_mem`** (`save_mem_alloc()` / `save_mem_free()` / `save_mem_reset()` growable `mmap` buffer) and **`save_file`** (`save_file_create()` / `save_file_load()` / `save_file_close()`, versioned file sealed on `MS_SYNC` + atomic `file_tmp_swap`). |
| [`utils/token.h`](utils/token.h) / [`.c`](utils/token.c) | S-expression lexer (`token_init()`, `token_init_err()`, `token_ok()`) recognizing `(`, `)`, `;` comments, unbounded `struct str` symbols (`token_sym_char()`, `token_is_symbol()`), delimiter-bounded decimal/`0x` hex 64-bit integers (`str_parse_i64`/`str_parse_u64`), `token_float` literals, and quoted strings (`\"`, `\\`, `\n`, `\t`, `\r`, zero-copy unescaped slices, `memchr`-accelerated `token_unescape()`, string/comment-aware `token_goto_close()`) with `row:col` error reporting. |
| [`utils/config.h`](utils/config.h) / [`.c`](utils/config.c) | Error-latching S-expression reader (`config_read()` over `mmap` with 0-byte support or `config_read_mem()`, backed by `tokenizer`, with `reader_more()`, `reader_next_form()`, `reader_skip()`/`_rest()`, `reader_i64`/`u64`/`f64`/`bool`/`sym`/`str`/`str_view`/`sym_or_str()`, `const struct reader_table`) and pretty-printing writer (`config_write()` over `mmap`/geometric `mremap` + `file_tmp_commit()` or `config_write_mem()` into `strbuf`), finalized via `config_commit()` with `{0}`-safe `locus_cleanup(config_close)` abort/unlink. |

### Math, Text, & System Utilities

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/hash.h`](utils/hash.h) | `hash_u64()` (PCG-RXS-M-XS bijection) for integer keys and FNV-1a (`hash_init`, `hash_bytes`, `hash_str`, union-punned `hash_value`) for byte spans/structs. |
| [`utils/rng.h`](utils/rng.h) / [`.c`](utils/rng.c) | Deterministic 64-bit PCG-RXS-M-XS generator (`struct rng`, `make_rng(seed)`): `rng_step`, `rng_prob`, `rng_uni`, `rng_exp`, `rng_norm` (`[min, max)`). |
| [`utils/str.h`](utils/str.h) / [`.c`](utils/str.c) | 16-byte non-owning slice `struct str` (`make_str*`, `str_lit`, slicing, trimming, search, split, FNV-1a `str_hash`) and 24-byte owned growable NUL-terminated `struct strbuf` (`{0}` valid empty; `strbuf_init`/`free`/`clone`/`from`/`clear`, `strbuf_fmt`/`setf`/`insert`/`erase`/`replace`, `str_save`/`strbuf_load`); fixed-width `str_utoa`/`str_utox` + `strbuf_*`; prefix (`str_atod`/`atou`/`atox`) and strict (`str_parse_i64`/`u64`/`hex`) parsers; SI formatters (`str_scaled*`, `strbuf_scaled*`); `str_keycode_shift`; `struct rowcol`. |
| [`utils/color.h`](utils/color.h) / [`.c`](utils/color.c) | 4-byte `struct rgba` constructors/presets/`rgba_pack`, IEC 61966-2-1 sRGB <-> linear-premultiplied conversion (`srgb_u8_to_linear`, `linear_to_srgb_u8`, `rgba_to_linear_premul`, `rgba_unpremul_srgb`, `rgba_unpremul_srgb_u8`), and `struct hsv` <-> `rgba` conversion. |
| [`utils/image.h`](utils/image.h) / [`.c`](utils/image.c) | Top-down 8-bit RGBA `struct image` (`image_new`/`free`/`clone`/`flip_y`) and `libpng`/`libwebp`/`libturbojpeg` codec I/O with `image_dim_max` (`32768`) and `image_bytes_max` (`1 GiB`) caps, `pHYs`/JFIF DPI metadata, `image_detect_mem`/`ext`, `image_decode`/`load`, and atomic `.tmp` `image_encode`/`save`/`save_opts`. |
| [`utils/fs.h`](utils/fs.h) / [`.c`](utils/fs.c) | `path_home`/`concat`/`is_dir`/`is_file`; dotfile-skipping `dir_it_open()` / `dir_it_close()`; crash-safe `file_create_tmp` + `file_tmp_commit` / `file_tmp_swap` (`.tmp` -> target with `.bak` hardlink backup); `mfile_open()` / `mfile_close()`, `mfilew_create_tmp()` / `mfilew_close()`, and `mfile_writer_open()` / `close()`. |
| [`utils/time.h`](utils/time.h) | Nanosecond `uint64_t sys_ts` (`sys_nsec`, `sys_usec`, `sys_msec`, `sys_sec`), `sys_now()` (`CLOCK_MONOTONIC`), EINTR-safe `sys_sleep_until()`. |
| [`utils/err.h`](utils/err.h) | `<inf>` stdout macros (`info`, `infof`), `<file>:<line>: <err>` stderr macros (`err*`, `err*_errno`, `err*_posix`), and `abort()`-ing `fail*` counterparts. |
