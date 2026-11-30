/* symbol.c
   Rémi Attab (remi.attab@gmail.com), 01 Aug 2021
   FreeBSD-style copyright and disclaimer apply
*/

#include "utils/symbol.h"
#include "utils/save.h"


// -----------------------------------------------------------------------------
// symbol
// -----------------------------------------------------------------------------

extern inline struct str symbol_str(const struct symbol *);
extern inline hash_val symbol_hash(const struct symbol *);
extern inline int symbol_cmp(const struct symbol *lhs, const struct symbol *rhs);
extern inline bool symbol_eq(const struct symbol *lhs, const struct symbol *rhs);
extern inline bool symbol_char(char c);


static void symbol_normalize(struct symbol *symbol)
{
    while (symbol->len && !symbol->c[symbol->len - 1])
        symbol->len--;
    memset(symbol->c + symbol->len, 0, symbol_cap - symbol->len);
    symbol->zero = 0;
}

struct symbol make_symbol(const char *str)
{
    return make_symbol_len(str, str ? strnlen(str, symbol_cap) : 0);
}

struct symbol make_symbol_len(const char *str, size_t len)
{
    assert(len <= symbol_cap);
    struct symbol symbol = { .len = (uint8_t) len, .zero = 0 };
    if (len) memcpy(symbol.c, str, len);
    symbol_normalize(&symbol);
    return symbol;
}

struct symbol make_symbol_str(struct str s)
{
    return make_symbol_len(s.str, s.len);
}

struct symbol symbol_concat(const char *lhs, const char *rhs)
{
    size_t lhs_len = strnlen(lhs, symbol_cap);
    size_t rhs_len = strnlen(rhs, symbol_cap);
    assert(lhs_len + rhs_len <= symbol_cap);

    struct symbol symbol = { .len = (uint8_t) (lhs_len + rhs_len), .zero = 0 };
    if (lhs_len) memcpy(symbol.c, lhs, lhs_len);
    if (rhs_len) memcpy(symbol.c + lhs_len, rhs, rhs_len);

    symbol_normalize(&symbol);
    return symbol;
}


ssize_t symbol_parse(const char *base, size_t len, struct symbol *value)
{
    assert(value);
    if (!len) {
        *value = (struct symbol) {0};
        return 0;
    }

    const char *it = base;
    const char *end = it + len;
    it += str_skip_spaces(make_str(it, (size_t) (end - it)));

    const char *first = it;
    while (it < end && symbol_char(*it)) it++;
    if ((uint64_t) (it - first) > symbol_cap) return -1;

    *value = make_symbol_len(first, (size_t) (it - first));
    return it - base;
}

void symbol_save(const struct symbol *sym, struct save *save)
{
    save_write_magic(save, save_magic_symbol);
    save_write_value(save, sym->len);
    if (sym->len) save_write(save, sym->c, sym->len);
    save_write_magic(save, save_magic_symbol);
}

bool symbol_load(struct symbol *sym, struct save *save)
{
    *sym = (struct symbol) {0};
    if (!save_read_magic(save, save_magic_symbol)) return false;

    uint8_t len = 0;
    if (save_read(save, &len, sizeof(len)) != sizeof(len)) goto fail;
    if (len > symbol_cap) goto fail;

    if (len && save_read(save, sym->c, len) != len) goto fail;
    sym->len = len;
    symbol_normalize(sym);

    if (!save_read_magic(save, save_magic_symbol)) goto fail;
    return true;

  fail:
    *sym = (struct symbol) {0};
    return false;
}
