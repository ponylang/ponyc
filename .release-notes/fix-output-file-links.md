## Fix ponyc writing through a link at some of its output file names

ponyc writes some files under names that anyone can predict: the LLVM bitcode and LLVM IR files in the output directory, the C header for a package with `\c_api\` types, the temporary file beside the `--pass-timings-json` path, and, on 32-bit targets, the linker arguments file. ponyc opened each of these names and truncated what was there. If another local user who can write to that directory had put a symlink or a hard link at one of those names, ponyc overwrote the file that the link points to, with your permissions.

Now ponyc removes whatever is at the name and creates a new file. It never writes through a link. If ponyc can't remove what is at the name, the build fails and the error says why. If you put a symlink at one of these names on purpose, so that ponyc writes the file somewhere else, ponyc now replaces the symlink with a regular file.
