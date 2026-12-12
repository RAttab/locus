# Module: `utils`

General-purpose containers, S-expression configs, strings, hashing, RNG, and
Linux system wrappers (depends only on `common`).

> [`utils.h`](utils.h) is the centralized umbrella header exposing `common.h` and
> all active `utils/*.h` headers in topological order (`qtree.h` is excluded).
> [`utils.c`](utils.c) compiles all active `.c` implementations as one unity
> translation unit.

## Component Map

### Containers & Memory

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/arr.h`](utils/arr.h) / [`.c`](utils/arr.c) | Type-safe generic dynamic array `arr(T)` (`{ v, len, cap }`, `{0}` is valid empty). `arr_reserve()` allocates exact initial capacity; `arr_resize()` grows (zero-filling new slots) or shrinks `len`; `arr_grow()` / `arr_add()` / `arr_push()` / `arr_append()` / `arr_copy()` grow geometrically from `arr_init_cap` (`8`) and zero-initialize newly allocated capacity; `arr_erase()` / `arr_erase_slice()` compact tails in-place; `arr_sort()` / `arr_sort_r()` / `arr_unique()` / `arr_reverse()` / `arr_reverse_slice()` sort, compact sorted duplicates, and reverse elements in-place; `arr_clear()` keeps `cap`; `arr_free()` / `arr_cleanup()` (`locus_cleanup`-ready) free and reset to `{0}`. `arr_push()` is self-push safe and `arr_append()` asserts non-aliasing (`arr_raw_aliases()`). |
| [`utils/avlx.h`](utils/avlx.h) | X-header generating `{0}`-valid-empty pool-backed augmented AVL trees (`avlx_name`, `avlx_type`, `avlx_ctx`, `avlx_cmp`, optional `avlx_aug` & `avlx_linkage`). Uses 1-based `uint32_t` handles (`0` = nil) and link-preserving 2-child `erase()` so surviving node handles stay invariant across rotations and deletions. |
| [`utils/vec.h`](utils/vec.h), [`utils/vecx.h`](utils/vecx.h) | Typed dynamic arrays `vec16`, `vec32`, `vec64` (`{ len, cap, vals[] }`). `nullptr` is valid empty; `vec*_alloc()` / `vec*_clone()` allocate/copy, and `vec*_append()` / `grow()` (`[[nodiscard]]`) may reallocate and **must** have their return value reassigned. Includes `eq`, `sort`, `sort_fn`. |
| [`utils/ring.h`](utils/ring.h), [`utils/ringx.h`](utils/ringx.h) | Power-of-two FIFO ring buffers `ring16`, `ring32`, `ring64` (`max cap = UINT16_MAX`) with `ring*_alloc()` and monotonically wrapping 32-bit `head`/`tail` cursors. |
| [`utils/htable.h`](utils/htable.h) / [`.c`](utils/htable.c) | Open-addressed `uint64_t -> uint64_t` hash table (`8`-slot linear probe window, PCG hash). **Key `0` is reserved as empty (`assert(key)`)**. Value struct `{ len, cap, table }`; free with `htable_free()`. |
| [`utils/hset.h`](utils/hset.h) / [`.c`](utils/hset.c) | Intrusive FAM open-addressed `uint64_t` set (`8`-slot probe window). **Key `0` is reserved (`assert(key)`)**; `nullptr` is valid empty; allocate via `hset_alloc()` / `hset_from(...)`, copy via `hset_clone()`, free via `hset_free()`. `hset_put()` returns new pointer on resize. Supports `eq`, `diff`, `union`, `intersect`. |
| [`utils/bits.h`](utils/bits.h) / [`.c`](utils/bits.c) | Bitset with small-buffer optimization (`len <= 64` stored inline in `bits->bits`, `> 64` heap-allocated); `bits_init()` / `bits_free()` (resets to `{0}`), `bits_clear()`, `bits_copy()`, `u64_pop`/`clz`/`ctz`/`log2`, saturating adds, and `hash` support. |
| [`utils/qtree.h`](utils/qtree.h) / [`.c`](utils/qtree.c) | *Uncompiled draft* of a 64-byte-node cache-aligned spatial quadtree keyed by `struct coord` (not included in `src/utils.h` / `src/utils.c`; needs repair—see [`docs/todo.md`](../docs/todo.md)). |

### Persistence & Configuration

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/token.h`](utils/token.h) / [`.c`](utils/token.c) | S-expression lexer (`token_init()`, `token_init_err()`, `token_ok()`) recognizing `(`, `)`, `;` comments, unbounded `struct str` symbols (`token_sym_char()`, `token_is_symbol()`), delimiter-bounded decimal/`0x` hex 64-bit integers (`str_parse_i64`/`str_parse_u64`), `token_float` literals, and quoted strings (`\"`, `\\`, `\n`, `\t`, `\r`, zero-copy unescaped slices, `memchr`-accelerated `token_unescape()`, string/comment-aware `token_goto_close()`) with `row:col` error reporting. |
| [`utils/config.h`](utils/config.h) / [`.c`](utils/config.c) | Error-latching S-expression reader (`config_read()` over `mfile` with 0-byte support or `config_read_mem()`, backed by `tokenizer`, with `reader_more()`, `reader_next_form()`, `reader_skip()`/`_rest()`, `reader_i64`/`u64`/`f64`/`bool`/`sym`/`str`/`str_view`/`sym_or_str()`, `const struct reader_table`) and pretty-printing writer (`config_write()` buffered in `strbuf` and committed via `file_write_atomic()` with `.bak` backup, or `config_write_mem()` into `strbuf`), finalized via `config_commit()` with `{0}`-safe `locus_cleanup(config_close)`. |
| [`utils/json.h`](utils/json.h) / [`.c`](utils/json.c) | Arena-backed DOM JSON parser (`json_parse()`, `json_parse_opts()`, `json_free()`, `json_write()`, `json_depth_max = 256`) supporting strict RFC 8259 or tolerant trailing-comma mode, `quiet` error-latching (`struct json_err` with `row:col`), `json_foreach()` traversal, and typed lookup helpers (`json_obj_get[_ci]`, `json_arr_at`, `json_as_*`, `json_get_*`). |

### Math, Text, & System Utilities

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`utils/hash.h`](utils/hash.h) | `hash_u64()` (PCG-RXS-M-XS bijection) for integer keys and FNV-1a (`hash_init`, `hash_bytes`, `hash_str`, union-punned `hash_value`) for byte spans/structs. |
| [`utils/rng.h`](utils/rng.h) / [`.c`](utils/rng.c) | Deterministic 64-bit PCG-RXS-M-XS generator (`struct rng`, `make_rng(seed)`): `rng_step`, `rng_prob`, `rng_uni`, `rng_exp`, `rng_norm` (`[min, max)`). |
| [`utils/str.h`](utils/str.h) / [`.c`](utils/str.c) | 16-byte non-owning slice `struct str` (`make_str*`, `str_lit`, `str_fmt*`, slicing, trimming/stripping including `str_strip_suffix_ci`, `str_starts_with_ci`/`str_ends_with_ci`/`str_contains`/`str_contains_ci`, `str_has_char`, search, split, FNV-1a `str_hash`/`str_hash_ci`) and 24-byte owned growable NUL-terminated `struct strbuf` (`{0}` valid empty; `strbuf_init`/`free`/`clone`/`from`/`clear`, `strbuf_aliases`/`unalias`, `strbuf_fmt`/`setf`/`insert`/`erase`/`replace`, `strbuf_push_utf8`/`insert_utf8`); fixed-width `str_utoa`/`str_utox` + `strbuf_*`; prefix (`str_atod`/`atou`/`atox`) and strict (`str_parse_i64`/`u64`/`hex`) parsers; SI formatters (`str_scaled*`, `strbuf_scaled*`); ASCII predicates (`str_is_digit`/`alpha`/`alnum`/`upper_case`/`lower_case`/`space`/`ctrl`), `str_keycode_shift`; UTF-8 (`str_utf8_*`); `struct rowcol`. |
| [`utils/color.h`](utils/color.h) / [`.c`](utils/color.c) | 4-byte `struct rgba` constructors/presets/`rgba_eq`/`rgba_pack`, IEC 61966-2-1 sRGB <-> linear-premultiplied conversion (`srgb_u8_to_linear`, `linear_to_srgb_u8`, `rgba_to_linear_premul`, `rgba_unpremul_srgb`, `rgba_unpremul_srgb_u8`), and `struct hsv` <-> `rgba` conversion. |
| [`utils/image.h`](utils/image.h) / [`.c`](utils/image.c), [`utils/image_scale.c`](utils/image_scale.c) | Top-down 8-bit RGBA `struct image` (`image_new`/`free`/`clone`/`flip_y`), `libpng`/`libwebp`/`libturbojpeg` codec I/O with `image_dim_max` (`32768`) and `image_bytes_max` (`1 GiB`) caps, `pHYs`/JFIF DPI metadata, header-only dimension/DPI probing (`image_probe()`), aspect-preserving fit & box/bilinear downscaling (`image_fit_size()`, `image_downscale()`, `image_downscale_exact()`), `image_detect_mem`/`ext` (`struct str` paths), `image_decode`/`load`, and `file_write_atomic()` `image_encode`/`save`/`save_opts`. |
| [`utils/fs.h`](utils/fs.h) / [`fs_path.c`](utils/fs_path.c), [`fs_file.c`](utils/fs_file.c), [`fs_dir.c`](utils/fs_dir.c) | `str`/`strbuf`-standardized path, file, directory, and `mmap` library: path helpers (`path_home`/`cwd`/`is_abs`/`is_valid`/`is_valid_name`/`expand_home`/`normalize`/`join`/`parent`/`base`/`ext`/`stem`/`has_ext`/`rel`/`realpath`/`is_dir`/`is_file`/`resolve_dir`), file ops (`file_stat()` with `struct file_info`, `file_exists()`, `file_remove()`, `file_open_read()`/`file_close()`, `file_read_all()`/`file_read_fd()` capped at `file_read_default_max` = 64 MiB, `file_read_range()`/`file_read_range_fd()`, `file_write_atomic()` via `openat(O_CREAT\|O_EXCL)` + `renameat` with optional `.bak` hardlink backup, `file_fmt_size()`), directory ops (`dir_create()`, `dir_create_all()`, `dir_it_open()`/`dir_it_open_opt()`, sorted/filtered `dir_list()` into `dir_entry_arr`, `dir_walk()` capped at `dir_walk_depth_max` = 64 with `(dev, ino)` cycle detection), and read-only `mfile_open_opt()` / `mfile_open()` / `mfile_str()` / `mfile_close()`. |
| [`utils/time.h`](utils/time.h) | Nanosecond `uint64_t sys_ts` (`sys_nsec`, `sys_usec`, `sys_msec`, `sys_sec`), `sys_now()` (`CLOCK_MONOTONIC`), EINTR-safe `sys_sleep_until()`. |
| [`utils/err.h`](utils/err.h) | `<inf>` stdout macros (`info`, `infof`), `<file>:<line>: <err>` stderr macros (`err*`, `err*_errno`, `err*_posix`), and `abort()`-ing `fail*` counterparts. |
