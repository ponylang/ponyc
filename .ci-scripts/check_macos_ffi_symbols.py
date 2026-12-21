#!/usr/bin/env python3
"""Check that Pony FFI declarations bind the libc symbols that C code binds.

On x86-64 macOS, the system headers rename some libc functions: C code that
calls `opendir` binds `_opendir$INODE64`. A Pony `use @opendir` binds the plain
name, `_opendir`, which is an older version of the function. Nothing reports
the difference when the program compiles or links.

This script finds every C name that the Pony code under `packages/` and
`tools/` declares with `use @`, compiles a reference to each for x86-64 macOS,
and fails if the headers rename one. It ignores the `if` guard on a
declaration. To fix a declaration, call the function from C in the runtime, as
`ponyint_unix_opendir` does.

The symbol comes from the headers in HEADERS. When none of them declares a
name, the script looks for that name with a `$` suffix in the SDK's libSystem
symbol lists. If there is one, the script fails until you add the function's
header to HEADERS. It doesn't report a function that no header in HEADERS
declares and whose renamed symbol has no `$` suffix.

Needs macOS with the Xcode command line tools. An arm64 Mac works.

Run: python3 .ci-scripts/check_macos_ffi_symbols.py
Exits 0 if it finds no problem, 1 if it finds one or can't run.
"""
import pathlib
import re
import subprocess
import sys
import tempfile

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
PONY_DIRS = ("packages", "tools")

HEADERS = (
    "arpa/inet.h",
    "dirent.h",
    "fcntl.h",
    "math.h",
    "net/if.h",
    "netdb.h",
    "signal.h",
    "stdio.h",
    "stdlib.h",
    "string.h",
    "sys/ioctl.h",
    "sys/socket.h",
    "sys/stat.h",
    "sys/time.h",
    "sys/uio.h",
    "sys/wait.h",
    "time.h",
    "unistd.h",
)

# A function that the headers rename. If its symbol comes back without the
# rename, the check can't detect any renamed function.
CANARY = "opendir"
CANARY_SYMBOL = "opendir$INODE64"

DECLARATION = re.compile(
    r'^[ \t]*use\s+@\s*"?([A-Za-z_]\w*)"?[ \t]*\[', re.M)
# clang has a different error message for its builtin functions.
UNDECLARED = re.compile(
    r"error: (?:use of undeclared identifier"
    r"|call to undeclared library function) '(\w+)'")
REFERENCE = re.compile(r'^_ref_(\w+):\n\s+\.quad\s+_(\S+)$', re.M)
RENAMED_EXPORT = re.compile(r"_([A-Za-z_]\w*)\$\w+")
MACOS_VERSION = re.compile(r"^set\(PONY_OSX_PLATFORM ([\d.]+)\)$", re.M)


class CheckError(Exception):
    """The check couldn't run, so the declarations are unchecked."""


def macos_version(cmake_text):
    """The macOS version that ponyc builds programs for."""
    match = MACOS_VERSION.search(cmake_text)
    if match is None:
        raise CheckError("CMakeLists.txt doesn't set PONY_OSX_PLATFORM")
    return match.group(1)


def declarations(files):
    """Map each C name that `files` declares to its `path:line` places.

    `files` has (path, text) pairs.
    """
    places = {}
    for path, text in files:
        for match in DECLARATION.finditer(text):
            line = text.count("\n", 0, match.start(1)) + 1
            places.setdefault(match.group(1), []).append(f"{path}:{line}")
    return places


def c_source(names):
    """C that takes the address of each name."""
    lines = [f"#include <{header}>" for header in HEADERS]
    lines += [f"void* ref_{name} = (void*)&{name};" for name in names]
    return "\n".join(lines) + "\n"


def undeclared_names(diagnostics):
    """The names that clang reports as undeclared."""
    names = set()
    for line in diagnostics.splitlines():
        if "error:" not in line:
            continue
        match = UNDECLARED.search(line)
        if match is None:
            raise CheckError(f"unexpected clang error: {line}")
        names.add(match.group(1))
    return names


def referenced_symbols(assembly, names):
    """Map each name to the symbol that its reference in `assembly` binds."""
    symbols = dict(REFERENCE.findall(assembly))
    missing = [name for name in names if name not in symbols]
    if missing:
        raise CheckError(f"no symbol in clang's output for {missing}")
    return symbols


def names_with_renamed_exports(tbd_text):
    """The names that have a `$` suffix in libSystem's symbol lists."""
    return set(RENAMED_EXPORT.findall(tbd_text))


def problems(places, symbols, renamed_exports):
    """One message for each name whose declaration is or may be wrong.

    `symbols` maps each name that a header declares to the symbol C code binds.
    """
    found = []
    for name in sorted(places):
        where = ", ".join(places[name])
        if name not in symbols:
            if name in renamed_exports:
                found.append(
                    f"{where}: no header in HEADERS declares `{name}`, and "
                    "libSystem has a version of it with a `$` suffix. To "
                    "check which version C code binds, add its header to "
                    "HEADERS in .ci-scripts/check_macos_ffi_symbols.py.")
        elif symbols[name] != name:
            found.append(
                f"{where}: `use @{name}` binds `{name}`, but on x86-64 macOS "
                f"C code binds `{symbols[name]}`. Call it from a function in "
                "the runtime, as `ponyint_unix_opendir` does.")
    return found


def run(*args):
    return subprocess.run(args, capture_output=True, text=True, check=False)


def output_of(*args):
    result = run(*args)
    if result.returncode != 0:
        raise CheckError(f"{' '.join(args)} failed:\n{result.stderr}")
    return result.stdout


def header_symbols(names, version):
    """Map each of `names` that a header declares to the symbol C code binds."""
    clang = ("xcrun", "--sdk", "macosx", "clang", "-target",
             f"x86_64-apple-macos{version}", "-w", "-ferror-limit=0")
    with tempfile.TemporaryDirectory() as work:
        source = pathlib.Path(work) / "names.c"
        source.write_text(c_source(names), encoding="utf-8")
        undeclared = undeclared_names(
            run(*clang, "-fsyntax-only", str(source)).stderr)
        declared = [name for name in names if name not in undeclared]
        source.write_text(c_source(declared), encoding="utf-8")
        assembly = output_of(*clang, "-S", "-o", "-", str(source))
    return referenced_symbols(assembly, declared)


def libsystem_symbol_lists():
    """The text of the SDK's symbol lists for libSystem and its parts."""
    sdk = output_of("xcrun", "--sdk", "macosx", "--show-sdk-path").strip()
    lib = pathlib.Path(sdk) / "usr/lib"
    lists = [lib / "libSystem.tbd", *sorted((lib / "system").glob("*.tbd"))]
    return "\n".join(path.read_text(encoding="utf-8") for path in lists)


def main():
    places = declarations(
        (path.relative_to(REPO_ROOT), path.read_text(encoding="utf-8"))
        for directory in PONY_DIRS
        for path in sorted((REPO_ROOT / directory).rglob("*.pony")))
    if not places:
        raise CheckError(f"no FFI declarations in {' or '.join(PONY_DIRS)}")

    version = macos_version(
        (REPO_ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))
    symbols = header_symbols(sorted({*places, CANARY}), version)
    if symbols.get(CANARY) != CANARY_SYMBOL:
        raise CheckError(
            f"C code binds `{symbols.get(CANARY)}` for `{CANARY}`, not "
            f"`{CANARY_SYMBOL}`, so this check can't detect renamed functions")

    renamed_exports = names_with_renamed_exports(libsystem_symbol_lists())
    if CANARY not in renamed_exports:
        raise CheckError(
            f"the SDK's libSystem symbol lists have no `{CANARY_SYMBOL}`")

    found = problems(places, symbols, renamed_exports)
    for problem in found:
        print(problem, file=sys.stderr)
    print(f"checked {len(places)} FFI names: {len(found)} problem(s)")
    return 1 if found else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except CheckError as error:
        print(f"check_macos_ffi_symbols: {error}", file=sys.stderr)
        sys.exit(1)
