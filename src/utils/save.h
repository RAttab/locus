/* save.h
   Rémi Attab (remi.attab@gmail.com), 01 Jul 2021
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

struct htable;
struct vec32;
struct vec64;
struct symbol;


// -----------------------------------------------------------------------------
// magic
// -----------------------------------------------------------------------------

enum save_magic : uint8_t
{
    save_magic_nil    = 0x00,

    save_magic_vec32  = 0x01,
    save_magic_vec64  = 0x02,
    save_magic_ring16 = 0x03,
    save_magic_ring32 = 0x04,
    save_magic_ring64 = 0x05,
    save_magic_htable = 0x06,
    save_magic_symbol = 0x07,
    save_magic_heap   = 0x08,
    save_magic_bits   = 0x09,
    save_magic_str    = 0x0A,

    save_magic_len,
};

static_assert(sizeof(enum save_magic) == 1);


// -----------------------------------------------------------------------------
// save
// -----------------------------------------------------------------------------

struct save;

bool save_eof(struct save *);
size_t save_cap(struct save *);
size_t save_len(struct save *);
void *save_bytes(struct save *);

// -----------------------------------------------------------------------------
// save_mem
// -----------------------------------------------------------------------------

void save_mem_free(struct save *);
locus_alloc(save_mem_free) struct save *save_mem_alloc(void);

void save_mem_reset(struct save *);


// -----------------------------------------------------------------------------
// save_file
// -----------------------------------------------------------------------------

void save_file_close(struct save *);
locus_alloc(save_file_close) struct save *save_file_create(const char *path, uint8_t version);
locus_alloc(save_file_close) struct save *save_file_load(const char *path);
uint8_t save_file_version(struct save *);


// -----------------------------------------------------------------------------
// read/write
// -----------------------------------------------------------------------------

size_t save_write(struct save *, const void *src, size_t len);

#define save_write_value(save, _value)                  \
    do {                                                \
        typeof(_value) value = (_value);                \
        (void) save_write(save, &value, sizeof(value)); \
    } while (false)

#define save_write_from(save, _ptr)                     \
    do {                                                \
        typeof(_ptr) ptr = (_ptr);                      \
        (void) save_write(save, ptr, sizeof(*ptr));     \
    } while (false)

size_t save_read(struct save *, void *dst, size_t len);
size_t save_read_skip(struct save *, size_t len);

#define save_read_type(save, type)                      \
    ({                                                  \
        type value = {0};                               \
        (void) save_read(save, &value, sizeof(value));  \
        value;                                          \
    })

#define save_read_into(save, _ptr)                      \
    do {                                                \
        typeof(_ptr) ptr = (_ptr);                      \
        (void) save_read(save, ptr, sizeof(*ptr));      \
    } while (false)

size_t save_copy(struct save *dst, struct save *src, size_t len);

void save_write_magic(struct save *, enum save_magic);
[[nodiscard]] bool save_read_magic(struct save *, enum save_magic exp);


// -----------------------------------------------------------------------------
// containers
// -----------------------------------------------------------------------------

void save_write_htable(struct save *, const struct htable *);
bool save_read_htable(struct save *, struct htable *);

void save_write_vec32(struct save *, const struct vec32 *);
bool save_read_vec32(struct save *, struct vec32 **);

void save_write_vec64(struct save *, const struct vec64 *);
bool save_read_vec64(struct save *, struct vec64 **);


// -----------------------------------------------------------------------------
// prof
// -----------------------------------------------------------------------------

void save_prof(struct save *);
void save_prof_dump(struct save *);
