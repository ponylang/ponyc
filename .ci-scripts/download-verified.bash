#!/usr/bin/env bash
#
# Download a file with curl retries and verify its SHA-256 or SHA-512 digest
# before placing it at the destination path.
#
# Usage: bash download-verified.bash [--sha512] <url> <dest> <expected-digest>
#
# Optional environment variables:
#   CURL_RETRY            Number of curl retries on error (default: 5).
#   CURL_RETRY_DELAY      Delay in seconds between retries (default: 5).
#   CURL_CONNECT_TIMEOUT  TCP connect timeout in seconds (default: 30).
#   CURL_SPEED_LIMIT      Minimum transfer rate in bytes/sec (default: 1024).
#   CURL_SPEED_TIME       Seconds below CURL_SPEED_LIMIT before aborting (default: 60).
set -euo pipefail

hash_bits=256
if [ "$#" -gt 0 ] && [ "$1" = "--sha512" ]; then
  hash_bits=512
  shift
fi

if [ "$#" -ne 3 ]; then
  echo "Usage: $0 [--sha512] <url> <dest> <expected-digest>" >&2
  exit 1
fi

url="$1"
dest="$2"
expected_digest="$3"

if [ -z "$url" ] || [ -z "$dest" ]; then
  echo "URL and destination path must be non-empty" >&2
  exit 1
fi

if [ -d "$dest" ] || [[ "$dest" == */ ]]; then
  echo "Destination path must be a file, not a directory: $dest" >&2
  exit 1
fi

if [[ "$dest" == *$'\n'* ]]; then
  echo "Destination path must not contain a newline" >&2
  exit 1
fi

hex_len=$((hash_bits / 4))
digest_re="^[[:xdigit:]]{${hex_len}}$"
if ! (LC_ALL=C; [[ "$expected_digest" =~ $digest_re ]]); then
  echo "Invalid SHA-${hash_bits} digest: $expected_digest" >&2
  exit 1
fi

sum_cmd="sha${hash_bits}sum"
if command -v "$sum_cmd" >/dev/null 2>&1; then
  verify_cmd=("$sum_cmd" -c -)
elif command -v shasum >/dev/null 2>&1; then
  verify_cmd=(shasum -a "$hash_bits" -c -)
else
  echo "Neither ${sum_cmd} nor shasum is available to verify SHA-${hash_bits}" >&2
  exit 1
fi

retry="${CURL_RETRY:-5}"
retry_delay="${CURL_RETRY_DELAY:-5}"
connect_timeout="${CURL_CONNECT_TIMEOUT:-30}"
speed_limit="${CURL_SPEED_LIMIT:-1024}"
speed_time="${CURL_SPEED_TIME:-60}"

tmp=""
trap '[ -z "${tmp:-}" ] || rm -f -- "$tmp"' EXIT

tmp=$(mktemp -- "${dest}.XXXXXX")
curl -fsSL \
  --connect-timeout "$connect_timeout" \
  --speed-limit "$speed_limit" \
  --speed-time "$speed_time" \
  --retry "$retry" \
  --retry-delay "$retry_delay" \
  --retry-all-errors \
  -o "$tmp" \
  -- "$url"
printf '%s  %s\n' "$expected_digest" "$tmp" | "${verify_cmd[@]}"
mv -f -- "$tmp" "$dest"
tmp=""
