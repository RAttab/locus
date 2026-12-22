/* b64.h
   Rémi Attab (remi.attab@gmail.com), 22 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// b64 (RFC 4648 standard base64)
// -----------------------------------------------------------------------------

// Returns the exact encoded length (including '=' padding) for `raw_len` bytes.
[[nodiscard]] size_t b64_encoded_len(size_t raw_len);

// Clears `out` on entry and writes RFC 4648 standard base64 (`A-Z`, `a-z`,
// `0-9`, `+`, `/`, `=` padding) for `src[0..len)`.
void b64_encode(const void *src, size_t len, struct strbuf *out);

// Clears `out` on entry and decodes RFC 4648 standard base64 from `src`,
// ignoring ASCII whitespace (' ', '\t', '\n', '\r'). Rejects invalid
// characters, invalid padding, non-zero trailing pad bits, and trailing data
// after '=' padding, leaving `out` empty on error.
[[nodiscard]] bool b64_decode(struct str src, u8_arr *out);
