/* utils.c
   Rémi Attab (remi.attab@gmail.com), 28 Nov 2020
   FreeBSD-style copyright and disclaimer apply
*/

#include "utils.h"

#include <fcntl.h>
#include <dirent.h>
#include <langinfo.h>
#include <math.h>
#include <stdatomic.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <png.h>
#include <webp/decode.h>
#include <webp/encode.h>
#include <turbojpeg.h>

#include "utils/arr.c"
#include "utils/fs_path.c"
#include "utils/fs_file.c"
#include "utils/fs_dir.c"
#include "utils/mfile.c"
#include "utils/hash.c"
#include "utils/rng.c"
#include "utils/str.c"
#include "utils/strbuf.c"
#include "utils/str_conv.c"
#include "utils/str_f64.c"
#include "utils/bits.c"
#include "utils/b64.c"
#include "utils/hset.c"
#include "utils/color.c"
#include "utils/image.c"
#include "utils/image_probe.c"
#include "utils/image_scale.c"
#include "utils/htable.c"
#include "utils/config_reader.c"
#include "utils/config.c"
#include "utils/config_splice.c"
#include "utils/token.c"
#include "utils/json.c"
#include "utils/json_dom.c"
#include "utils/json_write.c"
