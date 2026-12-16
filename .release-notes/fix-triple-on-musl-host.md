## Fix `--triple` builds failing on a musl host for the host's own target

On a musl Linux host such as Alpine, passing the host's own target to `--triple` failed:

```
$ ponyc --triple x86_64-unknown-linux-musl
Error:
cross-compiling for x86_64-unknown-linux-musl requires --sysroot=<path>
  Searched: /usr/x86_64-linux-musl/, /usr/local/x86_64-linux-musl/,
           /usr/x86_64-linux-musl/libc/, /usr/local/x86_64-linux-musl/libc/
  Install a cross-toolchain or specify --sysroot explicitly.
```

`ponyc` treated the host's own musl target as a cross build and required a cross toolchain. The same build with no `--triple` worked. On a musl host, `--triple` with the host's own target is now a native build.

If you passed `--sysroot` to get past this error, `ponyc` built for the target's default CPU. That build is now a native build, so with no `--cpu` it's for the build machine's CPU. Pass `--cpu`, such as `--cpu=x86-64`, when the program has to run on other machines.
