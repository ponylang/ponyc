#!/bin/sh
# Cross-compilation test for the tier-3 cross jobs. Invoked from
# .github/workflows/ponyc-tier3.yml. Runs on the x86-64 host with a host ponyc
# and a cross libponyrt built by cross-libponyrt.sh.
#
# It does two things:
#   1. A small program is cross-compiled with the cross libponyrt.bc and run
#      under the emulator.
#   2. The stdlib is cross-compiled with the host ponyc pointed at the cross
#      libponyrt (PONYPATH) and run under the emulator.
#
# A debug preset tests debug code generation, and a release preset tests release
# code generation.
#
# Usage: cross-test.sh <preset> <cross_ponypath> <cross_args> <cross_runner> <stdlib_excludes>
#   preset          the CMake preset the host ponyc was configured with
#   cross_ponypath  cross libponyrt dir, relative to ponyc's output directory
#                   (e.g. ../rv64gc/debug)
#   cross_args      ponyc cross flags: --triple=.. --cpu=.. --link-arch=.. [--sysroot=..] <extra>
#   cross_runner    the emulator command (e.g. "qemu-riscv64 -L /usr/riscv64-linux-gnu/lib/")
#   stdlib_excludes stdlib test excludes (e.g. --exclude=net/)
set -eu

preset="$1"
cross_ponypath="$2"
cross_args="$3"
cross_runner="$4"
stdlib_excludes="$5"

# The SSL -D flag the build chose for this preset. CMake picks it from the SSL
# headers it builds against (find_package(OpenSSL) + LIBRESSL_VERSION_NUMBER
# check), which can belong to a different SSL library than the `openssl` binary
# on PATH. CMakeLists.txt records the flag in the cache.
#
# For cross builds this is still the HOST'S SSL detection. It gives the right
# flag only because the host and target sysroot currently ship the same SSL
# library (both Ubuntu 24.04 with OpenSSL 3). If they diverge, the flag must
# come from the target sysroot's headers instead.
cache="./build/build_$preset/CMakeCache.txt"
ssl_flag=$(sed -n 's/^PONY_SSL_FLAG:[A-Z]*=//p' "$cache" 2>/dev/null) || true
if [ -z "$ssl_flag" ]; then
    echo "cross-test.sh: no PONY_SSL_FLAG in $cache; configure the '$preset' preset first" >&2
    exit 1
fi

# ponyc's output directory is named after the build type, not after the preset.
# Map rather than strip a suffix: a preset that sets PONY_USES lands in a
# directory with those options appended (BUILD.md).
case "$preset" in
    debug|x86-64-debug)
        config=debug
        codegen_flag=-d
        ;;
    release|x86-64-release)
        config=release
        codegen_flag=
        ;;
    *)
        echo "cross-test.sh: unsupported preset '$preset'" >&2
        exit 1
        ;;
esac

# Move the host's libponyrt.bc aside, so the cross builds can't merge it.
cd "build/$config"
mv libponyrt.bc libponyrt.bc.host

# 1. Cross-compile a program with the cross libponyrt.bc merged into it. It has
# to run and exit on its own. cross_args, cross_runner, and stdlib_excludes must
# word-split into multiple arguments.
#
# Then move the cross libponyrt.bc aside: the cross build produces it for end
# users who want LTO, but merging it into the stdlib test binary makes qemu
# runs impractically slow. The rest verifies cross-compilation, not LTO.
if [ -f "$cross_ponypath/libponyrt.bc" ]; then
    # shellcheck disable=SC2086
    PONYPATH="$cross_ponypath:." ./ponyc -b merged-runtime --pic $cross_args ../../examples/getting-started/helloworld
    # shellcheck disable=SC2086
    timeout 120 $cross_runner ./merged-runtime
    mv "$cross_ponypath/libponyrt.bc" "$cross_ponypath/libponyrt.bc.aside"
fi
# 2. The cross-compiled stdlib.
# shellcheck disable=SC2086
PONYPATH="$cross_ponypath:." ./ponyc $codegen_flag -b stdlib --pic --checktree $ssl_flag $cross_args ../../packages/stdlib
echo "Built $(pwd)/stdlib ($config codegen)"
# shellcheck disable=SC2086
$cross_runner ./stdlib --sequential $stdlib_excludes
if [ -f "$cross_ponypath/libponyrt.bc.aside" ]; then
    mv "$cross_ponypath/libponyrt.bc.aside" "$cross_ponypath/libponyrt.bc"
fi
mv libponyrt.bc.host libponyrt.bc
