## Fix `--sysroot` builds linking the build machine's file when the sysroot lacks one

Some libraries in a sysroot are linker scripts, which are text files that name other files by absolute path. glibc's `libc.so` is one, and it names `/usr/lib/libc.so.6`. With `--sysroot`, that means the file in the sysroot. If it wasn't there, `ponyc` linked the file with the same path on the build machine, without telling you.

Now you get an error that names the missing file:

```
cannot find /usr/lib/libc.so.6 inside /path/to/sysroot
```

If your build gets this error, your sysroot is incomplete, or its linker scripts name files outside it. Add the missing file to the sysroot. If the error names a path in `/lib`, a symbolic link may be missing that a root filesystem unpacked from packages doesn't have. Make it a relative link, such as `ln -s usr/lib /path/to/sysroot/lib`. A link to `/usr/lib` would lead to the build machine's files again.

Paths that already start with the sysroot, as in Debian's cross-compilers, work as before.
