## Include C headers in Windows archives

The Windows release and nightly ZIP files now contain the C headers in `include/pony`. If you installed `ponyc` from a Windows ZIP file, you previously had to get the headers separately to compile a C shim that uses `#include <pony.h>`.
