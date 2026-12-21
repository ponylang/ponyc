#!/usr/bin/env python3
"""Self-contained tests for check_macos_ffi_symbols.py.

They don't need macOS: the clang output and the SDK symbol lists are fixtures
in this file.

Run: python3 .ci-scripts/check_macos_ffi_symbols_test.py
Exits 0 if every check passes, 1 otherwise.
"""
import contextlib
import io
import pathlib
import sys
import tempfile

import check_macos_ffi_symbols as c

FAILURES = []


def check(label, got, want):
    if got != want:
        FAILURES.append(f"{label}: got {got!r}, want {want!r}")


def check_raises(label, fn):
    try:
        got = fn()
    except c.CheckError:
        return
    FAILURES.append(f"{label}: got {got!r}, want a CheckError")


PONY_SOURCE = '''use "time"
use @opendir[Pointer[_Handle]](name: Pointer[U8] tag)
  if linux
use @"close"[I32](fd: I32)
use @"llvm.fabs.f32"[F32](x: F32)
use
  @read[ISize](fd: I32)
use @ write[ISize](fd: I32)

primitive P
  let fixture: String = "use @stat[I32]()"
  // use @fstat[I32]()
'''

DIAGNOSTICS = """\
names.c:1:17: error: call to undeclared library function 'tolower' with type \
'int (int)'; ISO C99 and later do not support implicit function declarations \
[-Wimplicit-function-declaration]
    1 | void* a=(void*)&tolower;
      |                 ^
names.c:1:17: note: include the header <ctype.h> or explicitly provide a \
declaration for 'tolower'
names.c:2:17: error: use of undeclared identifier 'poll'
names.c:4:17: error: use of undeclared identifier 'pthread_slef'; did you mean \
'pthread_self'?
3 errors generated.
"""

ASSEMBLY = """\
	.section	__DATA,__data
	.globl	_ref_opendir                    ## @ref_opendir
	.p2align	3, 0x0
_ref_opendir:
	.quad	_opendir$INODE64

	.globl	_ref_getdirentries              ## @ref_getdirentries
	.p2align	3, 0x0
_ref_getdirentries:
	.quad	_getdirentries_is_not_available_when_64_bit_inodes_are_in_effect

	.globl	_ref_close                      ## @ref_close
	.p2align	3, 0x0
_ref_close:
	.quad	_close

.subsections_via_symbols
"""

TBD = """\
    symbols:         [ _close, '_close$NOCANCEL', _fdatasync, _opendir,
                       '_opendir$INODE64', '_pselect$DARWIN_EXTSN$NOCANCEL' ]
"""


def test_macos_version():
    check("version",
          c.macos_version("x\nset(PONY_OSX_PLATFORM 13.0.0)\ny\n"), "13.0.0")
    check_raises("no version", lambda: c.macos_version("project(x)\n"))


def test_declarations():
    places = c.declarations([("a.pony", PONY_SOURCE),
                             ("b.pony", "use @close[I32](fd: I32)\n")])
    check("names and places", places,
          {"opendir": ["a.pony:2"], "close": ["a.pony:4", "b.pony:1"],
           "read": ["a.pony:7"], "write": ["a.pony:8"]})


def test_undeclared_names():
    check("both wordings", c.undeclared_names(DIAGNOSTICS),
          {"tolower", "poll", "pthread_slef"})
    check("no errors", c.undeclared_names(""), set())
    check_raises("another error", lambda: c.undeclared_names(
        "names.c:1:10: fatal error: 'dirent.h' file not found\n"))


def test_referenced_symbols():
    names = ["close", "getdirentries", "opendir"]
    check("symbols", c.referenced_symbols(ASSEMBLY, names), {
        "opendir": "opendir$INODE64",
        "getdirentries":
            "getdirentries_is_not_available_when_64_bit_inodes_are_in_effect",
        "close": "close",
    })
    check_raises("a name with no symbol",
                 lambda: c.referenced_symbols(ASSEMBLY, [*names, "stat"]))


def test_names_with_renamed_exports():
    check("renamed exports", c.names_with_renamed_exports(TBD),
          {"close", "opendir", "pselect"})


def test_problems():
    symbols = {"close": "close", "opendir": "opendir$INODE64",
               "getdirentries": "getdirentries_is_not_available"}
    for name, renamed_exports, expected_text in (
            ("close", {"close"}, None),
            ("opendir", set(), "`opendir$INODE64`"),
            ("getdirentries", set(), "`getdirentries_is_not_available`"),
            ("statfs", {"statfs"}, "HEADERS"),
            ("fdatasync", {"statfs"}, None),
    ):
        found = c.problems({name: ["a.pony:1", "b.pony:2"]}, symbols,
                           renamed_exports)
        check(f"{name}: count", len(found), 0 if expected_text is None else 1)
        for problem in found:
            check(f"{name}: places",
                  problem.startswith("a.pony:1, b.pony:2: "), True)
            check(f"{name}: contains {expected_text}",
                  expected_text in problem, True)


def run_main(pony, symbols, tbd_text):
    """Run main() on a tree with one Pony file. Returns (exit code, stderr)."""
    saved = c.REPO_ROOT, c.header_symbols, c.libsystem_symbol_lists
    with tempfile.TemporaryDirectory() as work:
        root = pathlib.Path(work)
        (root / "packages").mkdir()
        (root / "packages/a.pony").write_text(pony, encoding="utf-8")
        (root / "CMakeLists.txt").write_text(
            "set(PONY_OSX_PLATFORM 13.0.0)\n", encoding="utf-8")
        c.REPO_ROOT = root
        c.header_symbols = lambda names, version: symbols
        c.libsystem_symbol_lists = lambda: tbd_text
        err = io.StringIO()
        try:
            with contextlib.redirect_stdout(io.StringIO()), \
                    contextlib.redirect_stderr(err):
                return c.main(), err.getvalue()
        finally:
            c.REPO_ROOT, c.header_symbols, c.libsystem_symbol_lists = saved


def test_main():
    canary = {"opendir": "opendir$INODE64"}
    close = "use @close[I32](fd: I32)\n"
    stat = "use @stat[I32]()\n"

    check("main: no problem",
          run_main(close, {**canary, "close": "close"}, TBD), (0, ""))
    code, err = run_main(stat, {**canary, "stat": "stat$INODE64"}, TBD)
    check("main: problem exit code", code, 1)
    check("main: problem on stderr", err.startswith("packages/a.pony:1: "),
          True)

    check_raises("main: no declarations",
                 lambda: run_main("actor Main\n", canary, TBD))
    check_raises("main: canary not renamed", lambda: run_main(
        close, {"opendir": "opendir", "close": "close"}, TBD))
    check_raises("main: canary not in the symbol lists", lambda: run_main(
        close, {**canary, "close": "close"}, "[ _opendir ]"))


def main():
    test_macos_version()
    test_declarations()
    test_undeclared_names()
    test_referenced_symbols()
    test_names_with_renamed_exports()
    test_problems()
    test_main()
    if FAILURES:
        print("FAILURES:")
        for failure in FAILURES:
            print(f"  {failure}")
        return 1
    print("check_macos_ffi_symbols: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
