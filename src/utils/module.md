# Module: `utils`

General-purpose containers, memory-mapped persistence, lock-free IPC,
S-expression configs, strings, hashing, RNG, and Linux system wrappers (depends
only on `common`).

> Unlike other modules, `utils` has no single umbrella header; include individual
> `utils/<name>.h` headers as needed. [`../utils.c`](../utils.c) compiles all
> active `.c` implementations as one unity translation unit.

## Component Map

### Containers & Memory

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`vec.h`](vec.h), [`vecx.h`](vecx.h) | Typed dynamic arrays `vec16`, `vec32`, `vec64` (`{ len, cap, vals[] }`). `nullptr` is valid empty; `vec*_append()` / `grow()` may reallocate and **must** have their return value reassigned. Includes `eq`, `sort`, `sort_fn`. |
| [`ring.h`](ring.h), [`ringx.h`](ringx.h) | Power-of-two FIFO ring buffers `ring16`, `ring32`, `ring64` (`max cap = UINT16_MAX`) with monotonically wrapping 32-bit `head`/`tail` cursors, full binary `save`/`load`, and `ring_ack` incremental `save_delta`/`load_delta`. |
| [`htable.h`](htable.h) / [`.c`](htable.c) | Open-addressed `uint64_t -> uint64_t` hash table (`8`-slot linear probe window, PCG hash). **Key `0` is reserved as empty (`assert(key)`)**. Value struct `{ len, cap, table }`; free with `htable_reset()`. |
| [`hset.h`](hset.h) / [`.c`](hset.c) | Intrusive FAM open-addressed `uint64_t` set (`8`-slot probe window). **Key `0` is reserved (`assert(key)`)**; `nullptr` is valid empty; `hset_put()` returns new pointer on resize. Supports `eq`, `union`, `intersect`. |
| [`bits.h`](bits.h) / [`.c`](bits.c) | Bitset with small-buffer optimization (`len <= 64` stored inline in `bits->bits`, `> 64` heap-allocated) plus `u64_pop`/`clz`/`ctz`/`log2`, saturating adds, and `save`/`hash` support. |
| [`heap.h`](heap.h) / [`.c`](heap.c) | Anonymous `mmap`/`mremap` slab allocator for 8 size classes (`8, 16, ..., 64` bytes). Returns stable 32-bit byte offsets (`heap_ix`) that survive `mremap` relocation and serialize directly via `heap_save()`/`heap_load()`. |
| [`qtree.h`](qtree.h) / [`.c`](qtree.c) | *Uncompiled draft* of a 64-byte-node cache-aligned spatial quadtree keyed by `struct coord` (not included in `src/utils.c`; needs repair—see [`docs/todo.md`](../../docs/todo.md)). |

### Persistence, IPC, & Configuration

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`save.h`](save.h), [`save.c`](save.c), [`save_mem.c`](save_mem.c), [`save_file.c`](save_file.c), [`save_ring.c`](save_ring.c) | Unified binary stream `struct save` framed by `enum save_magic` byte sentinels and optional per-magic byte profiler (`save_prof`). Backends: **`save_mem`** (growable `mmap` buffer), **`save_file`** (versioned file sealed with magic on `MS_SYNC` + atomic `file_tmp_swap`), and **`save_ring`** (lock-free SPSC IPC ring using back-to-back `memfd_create` VMAs + `eventfd` wakeup). |
| [`symbol.h`](symbol.h) / [`.c`](symbol.c) | 32-byte value-type identifier (`uint8_t len`, `char c[30]`, trailing NUL `zero`), FNV-1a hashed (`symbol_hash`, `symbol_hash_c("lit")`), binary saveable. |
| [`token.h`](token.h) / [`.c`](token.c) | S-expression lexer recognizing `(`, `)`, `;` comments, symbols, `!atom`, `?atom_make`, `$0..$3` registers, `.`, and signed decimal / `0x` hex 64-bit integers with `row:col` error reporting. |
| [`config.h`](config.h) / [`.c`](config.c) | Structured S-expression reader (over `mfile` + `tokenizer`) and pretty-printing writer (over `mmap`/`mremap` + atomic `file_tmp_swap`), with `reader_field` / `writer_field` macros. |

### Math, Text, & System Utilities

| Header / Impl | Summary & Key Invariants |
| :--- | :--- |
| [`hash.h`](hash.h) | `hash_u64()` (PCG-RXS-M-XS bijection) for integer keys and FNV-1a (`hash_init`, `hash_bytes`, `hash_str`, union-punned `hash_value`) for byte spans/structs. |
| [`rng.h`](rng.h) / [`.c`](rng.c) | Deterministic 64-bit PCG-RXS-M-XS generator (`struct rng`): `rng_step`, `rng_prob`, `rng_uni`, `rng_exp`, `rng_norm` (`[min, max)`). |
| [`str.h`](str.h) / [`.c`](str.c) | `struct strbuf` bump string formatter; fixed-width `str_utoa`/`str_utox`; parsers `str_atod`/`atou`/`atox`; SI suffix formatters (`str_scaled`, `str_scaled_f`); US-ASCII shift map (`str_keycode_shift`); `struct rowcol`. |
| [`color.h`](color.h) / [`.c`](color.c) | 4-byte `struct rgba` constructors/presets and `struct hsv` <-> `rgba` conversion. |
| [`fs.h`](fs.h) / [`.c`](fs.c) | `path_home`/`concat`/`is_dir`/`is_file`; dotfile-skipping `dir_it`; crash-safe `file_create_tmp` + `file_tmp_swap` (`.tmp` -> target with `.bak` hardlink backup); `mfile` / `mfilew` / `mfile_writer` mmap wrappers. |
| [`net.h`](net.h) / [`.c`](net.c) | Non-blocking `TCP_NODELAY` `socket_listen` / `socket_connect`, `sockaddr_str`, and `signalfd`-based `SIGINT` descriptor (`sigintfd_*`). |
| [`user.h`](user.h) / [`.c`](user.c) | Up to 64 users (`user_id 0..63`, `user_set` 64-bit mask) with `getrandom()` 64-bit public/private tokens, `save` and `config` serialization. |
| [`time.h`](time.h) | Nanosecond `uint64_t sys_ts` (`sys_nsec`, `sys_usec`, `sys_msec`, `sys_sec`), `sys_now()` (`CLOCK_MONOTONIC`), EINTR-safe `sys_sleep_until()`. |
| [`err.h`](err.h) | `<inf>` stdout macros (`info`, `infof`), `<file>:<line>: <err>` stderr macros (`err*`, `err*_errno`, `err*_posix`), and `abort()`-ing `fail*` counterparts. |
