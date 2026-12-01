// Internal declarations shared by gfx.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef SYSTEM_GFX_PARTS_INCLUDED
#define SYSTEM_GFX_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.

namespace GFX {
void out_yes_no_status(const char *filename, int val);
}

#endif // SYSTEM_GFX_PARTS_INCLUDED
