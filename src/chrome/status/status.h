/* status.h
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// status
// -----------------------------------------------------------------------------

void chrome_status_log(enum status_type, struct str msg);
void chrome_status_log_ttl(enum status_type, struct str msg, sys_ts ttl);
bool chrome_status_log_active(void);
struct str chrome_status_log_str(void);
void chrome_status_close_popups(void);
unit chrome_status_pop_scroll_y(bool is_layer);
