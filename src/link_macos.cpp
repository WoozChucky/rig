// link_macos.cpp: link_executable on macOS (see link.h).

#include "link.h"

bool link_executable(Arena *a, Target t, Array<String> objects, Array<Link_Library> libraries, String objects_dir,
                     String output, String *error) {
    RIG_ASSERT(t == TARGET_MACOS_ARM64);  // no cross-linking yet
    (void)objects;
    (void)libraries;
    (void)objects_dir;
    (void)output;
    (void)run_linker;
    *error = string_copy(a, str("rig: error: rig can't link programs on macOS yet"));
    return false;
}
