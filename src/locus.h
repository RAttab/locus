/* locus.h
   Rémi Attab (remi.attab@gmail.com), 17 Dec 2026
   FreeBSD-style copyright and disclaimer apply
*/

#pragma once

#include "common.h"
#include "utils.h"
#include "chrome/types.h"

void locus_chrome_init(struct chrome_opts opts);
void locus_chrome_close(void);
