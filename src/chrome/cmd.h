/* cmd.h
   Rémi Attab (remi.attab@gmail.com), 11 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// command registry
// -----------------------------------------------------------------------------

void chrome_cmd_init(void);
void chrome_cmd_close(void);

ui_cmd_t chrome_cmd_add(struct ui_cmd_spec); // Registers & applies pending config overrides
#define chrome_cmd(...) chrome_cmd_add((struct ui_cmd_spec) { __VA_ARGS__ })


// -----------------------------------------------------------------------------
// config persistence (~/.locus/locus.cfg)
// -----------------------------------------------------------------------------

// Resolves ~/.locus/locus.cfg into out; returns false if HOME is unset/empty.
[[nodiscard]] bool chrome_cmd_config_path(struct strbuf *out);

// Loads (keybindings ...) overrides from path (nullptr -> ~/.locus/locus.cfg).
// Missing file returns true silently; malformed entries log <wrn> and are
// skipped; returns false on I/O or S-expression syntax/type errors.
[[nodiscard]] bool chrome_cmd_config_load(const char *path);
[[nodiscard]] bool chrome_cmd_config_load_mem(const char *name, const char *src, size_t len);

// Atomically saves delta-only (keybindings ...) overrides plus retained pending
// unknowns to path (nullptr -> ~/.locus/locus.cfg), preserving unrelated forms and
// comments verbatim.
[[nodiscard]] bool chrome_cmd_config_save(const char *path);
[[nodiscard]] bool chrome_cmd_config_save_mem(struct strbuf *out);


// -----------------------------------------------------------------------------
// shortcut reference modal (?)
// -----------------------------------------------------------------------------

bool chrome_shortcuts_is_open(void);
