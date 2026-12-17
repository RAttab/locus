/* status.h
   Rémi Attab (remi.attab@gmail.com), 15 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once


// -----------------------------------------------------------------------------
// status
// -----------------------------------------------------------------------------

void ux_status_log(enum status_type, struct str msg);
void ux_status_log_ttl(enum status_type, struct str msg, sys_ts ttl);
bool ux_status_log_active(void);
void ux_status_close_popups(void);
