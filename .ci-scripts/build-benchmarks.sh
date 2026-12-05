#!/bin/sh
#
# Compile every Pony benchmark program under benchmarks/. A package inside
# another package's directory is skipped: it is a library that its parent
# program imports, and compiling the parent compiles it.
#
# Usage: build-benchmarks.sh <ponyc> <ssl-flag>
#
#   ponyc     Path to the ponyc binary.
#   ssl-flag  The SSL define flag (e.g. -Dlibressl, -Dopenssl_3.0.x).

set -o errexit
set -o nounset

PONYC="$1"
SSL_FLAG="$2"

failed=""
for dir in $(find benchmarks -name '*.pony' | sed 's|/[^/]*$||' | sort -u); do
  parent=$(dirname "$dir")
  if ls "$parent"/*.pony > /dev/null 2>&1; then
    continue
  fi

  echo "--- $dir ---"
  if "$PONYC" -d -s --checktree "$SSL_FLAG" -o "$dir" "$dir"; then
    :
  else
    failed="$failed $dir"
  fi
done

if [ -n "$failed" ]; then
  printf '\nFailed benchmarks:%s\n' "$failed"
  exit 1
fi
