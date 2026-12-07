#!/usr/bin/env bash
#
# Build ponyc's runtime, or all of ponyc, with GCC for 32-bit x86 in an i386
# Alpine container. Run from the root of a fresh checkout on an x86-64 host
# with Docker: the container runs as root and writes into build/.
#
# Usage: i386-gcc-build.bash <mode>
#   runtime  build the libponyrt target in debug and release.
#            PONY_CROSS_LIBPONYRT configures only the runtime and the CRT
#            objects, with the same warning flags as a full build, so it needs
#            no LLVM.
#   restore  restore the i686 LLVM libs from the libs cache into build/libs.
#            If neither the main nor the branch cache has them, write
#            .libs-cache-miss and print a notice.
#   full     build all of ponyc in debug and release, with the restored libs.
# runtime and full build both configs before they exit, and exit nonzero if
# either failed. The script's own errors exit 3.
#
# On 32-bit targets GCC warns about some code that Clang accepts. ponyc's C
# builds with -Werror, so those warnings fail the build.
#
# The container runs under linux32, so uname -m, Python's platform.machine()
# and CMake all report i686, and the libs cache names the package that the
# i386 VM pushes. A container is enough because these builds run no tests: the
# only code they run is the GCC-built ponyc, compiling the self-hosted tools.
#
# restore reads LIBS_TAG, GITHUB_TOKEN and GITHUB_REPOSITORY from the
# environment, and GITHUB_ACTOR if it is set, and passes them into the
# container. It does not pass GITHUB_WORKSPACE: the cache scripts then write
# .libs-cache-miss to the checkout, which is the container's working directory.
set -euo pipefail

if [ $# -ne 1 ]; then
  echo "usage: i386-gcc-build.bash runtime|restore|full" >&2
  exit 3
fi
mode=$1
case "$mode" in
  runtime|restore|full) ;;
  *)
    echo "unknown mode: $mode" >&2
    exit 3
    ;;
esac

here="$(dirname "$0")"
env_file="$here/i386-alpine.env"
if [ ! -r "$env_file" ]; then
  echo "can't read $env_file" >&2
  exit 3
fi
# shellcheck source-path=SCRIPTDIR source=i386-alpine.env disable=SC1091
. "$env_file"
for var in ALPINE_BRANCH LIBS_PLATFORM; do
  if [ -z "${!var:-}" ]; then
    echo "$var isn't set in $env_file" >&2
    exit 3
  fi
done
image="i386/alpine:${ALPINE_BRANCH#v}"

docker_env=(-e MODE="$mode")
if [ "$mode" = restore ]; then
  for var in LIBS_TAG GITHUB_TOKEN GITHUB_REPOSITORY; do
    if [ -z "${!var:-}" ]; then
      echo "set $var" >&2
      exit 3
    fi
  done
  docker_env+=(-e LIBS_PLATFORM="$LIBS_PLATFORM" -e LIBS_TAG -e GITHUB_TOKEN
               -e GITHUB_REPOSITORY -e GITHUB_ACTOR)
fi

# The container script is a file in the checkout, not stdin, so a missing file
# fails the run rather than running nothing.
docker run --rm --platform linux/386 -v "$PWD":/src -w /src \
  "${docker_env[@]}" \
  "$image" linux32 sh -eu .ci-scripts/linux32/i386-gcc-container.sh
