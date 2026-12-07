#!/bin/sh
# The part of i386-gcc-build.bash that runs in the i386 Alpine container, with
# the checkout as the working directory. Run it with `sh -eu`. It reads:
#   MODE           runtime, restore or full (see i386-gcc-build.bash)
#   LIBS_PLATFORM  the libs cache label (restore)
#   LIBS_TAG       the libs cache tag (restore)
# Exits 3 on an unknown MODE.

case "$MODE" in
  runtime) apk add -q build-base cmake linux-headers ;;
  restore) apk add -q python3 ;;
  full) apk add -q build-base cmake git zlib-dev bash linux-headers \
          libressl-dev coreutils ;;
  *) echo "unknown MODE: $MODE" >&2; exit 3 ;;
esac

case "$(uname -m)" in
  i[3-6]86) ;;
  *) echo "the container reports $(uname -m), not 32-bit x86" >&2; exit 1 ;;
esac
echo "uname -m: $(uname -m)"

if [ "$MODE" = restore ]; then
  # A marker left by an earlier miss would make a later hit look like a miss.
  rm -f .libs-cache-miss
  python3 .ci-scripts/libs-cache/resolve_libs_cache.py --require-cache-hit \
    --skip-on-miss --branch-cache --platform "$LIBS_PLATFORM" \
    --tag "$LIBS_TAG"
  if [ -f .libs-cache-miss ]; then
    echo "::notice::No i686 LLVM libs cached for $LIBS_PLATFORM; skipping the 32-bit GCC build."
  fi
  exit 0
fi

case "$(gcc -dumpmachine)" in
  i[3-6]86-*) ;;
  *) echo "gcc targets $(gcc -dumpmachine), not 32-bit x86" >&2; exit 1 ;;
esac
echo "gcc: $(gcc -dumpmachine)"

# The checkout belongs to the runner's user, not root, so git refuses it and
# the version string loses its commit.
if [ "$MODE" = full ]; then
  git config --global --add safe.directory "$PWD"
fi

# Build every config, so one config's failure doesn't hide another's.
status=0
for config in debug release; do
  if [ "$MODE" = runtime ]; then
    # Only the libponyrt target: the CRT objects need compiler-rt sources from
    # the LLVM libs build.
    dir="build/i386-gcc-runtime-$config"
    if cmake -B "$dir" -S . -DPONY_CROSS_LIBPONYRT=ON \
         -DCMAKE_BUILD_TYPE="$config" \
         -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ &&
       cmake --build "$dir" --target libponyrt -j 4; then
      :
    else
      echo "::error::The $config runtime failed to build with 32-bit GCC."
      status=1
    fi
  else
    if cmake --preset "$config" \
         -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ &&
       cmake --build --preset "$config" -j 4; then
      :
    else
      echo "::error::The $config build failed with 32-bit GCC."
      status=1
    fi
  fi
done
exit "$status"
