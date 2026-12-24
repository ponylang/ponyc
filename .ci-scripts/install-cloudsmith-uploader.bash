#!/usr/bin/env bash
#
# Download, verify, and install the pinned cloudsmith-uploader binary for macOS.
#
# Usage: bash install-cloudsmith-uploader.bash <triple>
#   Supported triples: arm64-apple-darwin, x86-64-apple-darwin
#
# Optional environment variables:
#   INSTALL_DIR                  Destination directory for the binary (default: /tmp).
#   CLOUDSMITH_UPLOADER_BASE_URL Override the release base URL for testing.
set -euo pipefail

if [ "$#" -ne 1 ] || [ -z "$1" ]; then
  echo "Usage: $0 <triple>" >&2
  echo "Example: $0 arm64-apple-darwin" >&2
  exit 1
fi

TRIPLE="$1"
VERSION="0.3.0"

# SHA-512 digests from the ponylang/cloudsmith-uploader release .sha512 assets.
case "$TRIPLE" in
  arm64-apple-darwin)
    expected_sha512="67c3437652b695a40211c17ff3b7a444655bf2698bab221bd22507d995d1b1c01b34a30a6ad73436842a2e84a2facfa189f7de92a36a1cd338ede19465b7c23a"
    ;;
  x86-64-apple-darwin)
    expected_sha512="aa7869f2967c9f17e84e5d6e94c20008c0a122cb8b34e1b222d6fe7fe37ca441044bc93cb333b3e5c00bf170d60e6038e0fee48646dd6c8bfb52b425e7826341"
    ;;
  *)
    echo "Unsupported triple for cloudsmith-uploader ${VERSION}: $TRIPLE" >&2
    exit 1
    ;;
esac

base_url="${CLOUDSMITH_UPLOADER_BASE_URL:-https://github.com/ponylang/cloudsmith-uploader/releases/download/${VERSION}}"
install_dir="${INSTALL_DIR:-/tmp}"

if [ ! -d "$install_dir" ]; then
  echo "Install directory does not exist: $install_dir" >&2
  exit 1
fi

if [ -d "${install_dir}/cloudsmith-uploader" ]; then
  echo "Install target is a directory: ${install_dir}/cloudsmith-uploader" >&2
  exit 1
fi

workdir=""
staged=""
trap '[ -z "${staged:-}" ] || rm -f -- "$staged"; [ -z "${workdir:-}" ] || rm -rf -- "$workdir"' EXIT

# Without a template, mktemp ignores TMPDIR on macOS.
workdir=$(mktemp -d "${TMPDIR:-/tmp}/cloudsmith-uploader.XXXXXX")
archive="${workdir}/cloudsmith-uploader-${TRIPLE}.tar.gz"

bash "$(dirname "$0")/download-verified.bash" \
  --sha512 \
  "${base_url}/cloudsmith-uploader-${TRIPLE}.tar.gz" \
  "$archive" \
  "$expected_sha512"

mkdir -p "${workdir}/extract"
tar -xzf "$archive" -C "${workdir}/extract"

staged=$(mktemp -- "${install_dir}/cloudsmith-uploader.XXXXXX")
cp -- "${workdir}/extract/${VERSION}/bin/cloudsmith-uploader" "$staged"
chmod -- 0755 "$staged"
mv -f -- "$staged" "${install_dir}/cloudsmith-uploader"
staged=""
