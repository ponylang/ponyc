## Fix ponyc deleting files outside the output directory on macOS

On macOS, when you build without `--strip`, ponyc removes the `<program>.dSYM` and `<program>.lto_objects` directories next to the program that it builds. If one of those names was a symlink to a directory, ponyc deleted the contents of the directory that the symlink points to. Another local user who can write to your output directory could put such a symlink there and make your build delete your files. If that user created one of those directories before your build, they could also put a symlink in place of a directory inside it while ponyc removed it, with the same result.

Now ponyc removes such a symlink as a link and leaves the directory that it points to alone. If a symlink appears while ponyc removes the directory, ponyc doesn't follow it.
