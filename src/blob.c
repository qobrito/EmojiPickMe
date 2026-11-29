/* data/emoji.dat (see tools/gendata.py) is glued into the executable as
 * is: the assembler's .incbin copies the file's bytes into .rodata, so
 * there is nothing to install next to the binary. */
#include "data.h"

__asm__(".section .rodata\n"
        ".balign 16\n"
        ".global emoji_blob\n"
        "emoji_blob:\n"
        ".incbin \"" DATA_FILE "\"\n"
        ".global emoji_blob_end\n"
        "emoji_blob_end:\n"
        ".previous\n");
