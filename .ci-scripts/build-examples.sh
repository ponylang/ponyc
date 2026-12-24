#!/bin/sh
#
# Compile every example under examples/. A directory inside an example is one of
# that example's packages, so it isn't compiled by itself. Directories whose
# path contains "ffi-" link against a C library that the reader builds by hand,
# so they are only checked with `--pass verify`, which doesn't link.
#
# Usage: build-examples.sh <ponyc> <ssl-flag>
#
#   ponyc     Path to the ponyc binary.
#   ssl-flag  The SSL define flag (e.g. -Dlibressl, -Dopenssl_3.0.x).

set -o errexit
set -o nounset

PONYC="$1"
SSL_FLAG="$2"

# Whether a directory above $1, and below examples/, has .pony files.
in_example() {
  parent=$(dirname "$1")
  while [ "$parent" != "examples" ]; do
    for file in "$parent"/*.pony; do
      [ -e "$file" ] && return 0
    done
    parent=$(dirname "$parent")
  done
  return 1
}

failed=""
for dir in $(find examples -name '*.pony' | sed 's|/[^/]*$||' | sort -u); do
  [ "$dir" = "examples" ] && continue
  in_example "$dir" && continue

  echo "--- $dir ---"
  case "$dir" in
    *ffi-*) set -- --pass verify ;;
    *) set -- -d -s -o "$dir" ;;
  esac

  if "$PONYC" "$@" --checktree "$SSL_FLAG" "$dir"; then
    :
  else
    failed="$failed $dir"
  fi
done

if [ -n "$failed" ]; then
  printf '\nFailed examples:%s\n' "$failed"
  exit 1
fi
