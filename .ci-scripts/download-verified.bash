#!/usr/bin/env bash
#
# Download a file with curl retries and verify its SHA-256 digest before placing
# it at the destination path.
#
# Usage: bash download-verified.bash <url> <dest> <expected-sha256>
#
# Optional environment variables:
#   CURL_RETRY            Number of curl retries on error (default: 5).
#   CURL_RETRY_DELAY      Delay in seconds between retries (default: 5).
#   CURL_CONNECT_TIMEOUT  TCP connect timeout in seconds (default: 30).
#   CURL_SPEED_LIMIT      Minimum transfer rate in bytes/sec (default: 1024).
#   CURL_SPEED_TIME       Seconds below CURL_SPEED_LIMIT before aborting (default: 60).
set -euo pipefail

if [ "$#" -ne 3 ]; then
  echo "Usage: $0 <url> <dest> <expected-sha256>" >&2
  exit 1
fi

url="$1"
dest="$2"
expected_sha256="$3"

if [ -z "$url" ] || [ -z "$dest" ]; then
  echo "URL and destination path must be non-empty" >&2
  exit 1
fi

if [ -d "$dest" ] || [[ "$dest" == */ ]]; then
  echo "Destination path must be a file, not a directory: $dest" >&2
  exit 1
fi

if ! (LC_ALL=C; [[ "$expected_sha256" =~ ^[[:xdigit:]]{64}$ ]]); then
  echo "Invalid SHA-256 digest: $expected_sha256" >&2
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
printf '%s  %s\n' "$expected_sha256" "$tmp" | sha256sum -c -
mv -f -- "$tmp" "$dest"
tmp=""
