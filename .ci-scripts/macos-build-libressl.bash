#!/usr/bin/env bash

# Builds LibreSSL's static libraries for the macOS architecture it runs on, and
# puts them in lib/libressl/darwin-<arch>. pony-dep links with these, so that it
# runs on a Mac that has no TLS library installed.
#
# The "Update vendored LibreSSL" workflow runs this on the machines that build
# the macOS releases.

set -o errexit
set -o nounset
set -o pipefail

version="4.3.5"
# From https://ftp.openbsd.org/pub/OpenBSD/LibreSSL/SHA256
sha256="62d34978f5f78dbc639e3a8ebd9c9caac45f0965e03c6fb32896845c5e67dfb7"

case "$(uname -m)" in
  arm64) dir=darwin-arm64 ;;
  x86_64) dir=darwin-x86-64 ;;
  *) echo "Unsupported architecture: $(uname -m)" >&2; exit 1 ;;
esac

repo_root="$(cd "$(dirname "$0")/.." && pwd)"

# The libraries must run on every macOS version that ponyc's own binaries do.
deployment_target="$(sed -n 's/^set(PONY_OSX_PLATFORM \([0-9.]*\))$/\1/p' \
  "${repo_root}/CMakeLists.txt")"
if [ -z "${deployment_target}" ]; then
  echo "PONY_OSX_PLATFORM not found in CMakeLists.txt" >&2
  exit 1
fi

work_dir="$(mktemp -d)"
trap 'rm -rf "${work_dir}"' EXIT

tarball="libressl-${version}.tar.gz"
curl -fsSL --retry 5 -o "${work_dir}/${tarball}" \
  "https://github.com/libressl/portable/releases/download/v${version}/${tarball}"
echo "${sha256}  ${work_dir}/${tarball}" | shasum -a 256 -c -
tar -xzf "${work_dir}/${tarball}" -C "${work_dir}"

# macOS keeps its certificate authorities in /etc/ssl/cert.pem. LibreSSL's own
# default is a relative path, which would read certificates and configuration
# from the directory a program is run in.
cmake -S "${work_dir}/libressl-${version}" -B "${work_dir}/build" \
  -DOPENSSLDIR=/etc/ssl \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="${deployment_target}" \
  -DBUILD_SHARED_LIBS=OFF \
  -DLIBRESSL_APPS=OFF \
  -DLIBRESSL_TESTS=OFF
cmake --build "${work_dir}/build" --parallel

cert_path="$(strings -a "${work_dir}/build/crypto/libcrypto.a" |
  grep 'cert\.pem$' | sort -u)"
if [ "${cert_path}" != "/etc/ssl/cert.pem" ]; then
  echo "Unexpected default certificate path: ${cert_path}" >&2
  exit 1
fi

out="${repo_root}/lib/libressl/${dir}"
mkdir -p "${out}"
cp "${work_dir}/build/ssl/libssl.a" "${work_dir}/build/crypto/libcrypto.a" \
  "${work_dir}/libressl-${version}/COPYING" "${out}/"
shasum -a 256 "${out}"/*.a
