/* editor.c
   Rémi Attab (remi.attab@gmail.com), 23 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "editor.h"
#include "ux.h"
#include "engine.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <unistd.h>


#include "editor/coord.c"
