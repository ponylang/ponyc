## Fix `--sysroot` builds linking against the build machine's libraries

When you built a program for your own platform with `--sysroot`, ponyc still used some of the build machine's directories. The program could be linked against libraries that aren't in the sysroot:

* ponyc took the newest GCC on the machine, even if the sysroot had its own. It now takes the GCC in the sysroot. If the sysroot has none for the target, ponyc looks outside it, as before. This also applies when you build for another platform.
* ponyc searched the build machine's `/usr/local/lib` and `/opt/local/lib` for libraries, and `/usr/local/cxx_atomics` on DragonFly. It now searches only the `/usr/local/lib` in the sysroot.
* In a Nix environment, ponyc used the libraries, C headers and dynamic linker from the environment. It now ignores the Nix environment in these builds.

If you need a library from outside the sysroot, name its directory with `--lib-path`.

When you build for macOS, `--sysroot` names an SDK, and nothing changes.
