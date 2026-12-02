#!/usr/bin/env bash
#
# Provision a FreeBSD VM on the GitHub Actions host (qemu), install the ponyc
# build dependencies, and rsync the checkout into it. Shared by the libs-cache
# warmer (update-lib-cache.yml) and ponyc-tier3.yml; see
# ../libs-cache/README.md for how the two call it. Reads
# FREEBSD_VERSION (e.g. 15.1) and GITHUB_WORKSPACE from the environment; leaves
# a booted VM at 'ssh -i vm_key -p 2222 freebsd@localhost' with the source under
# /home/freebsd/ponyc.
set -euo pipefail

: "${FREEBSD_VERSION:?set FREEBSD_VERSION, e.g. 15.1}"

case "$FREEBSD_VERSION" in
  15.1)
    # From releases/VM-IMAGES/15.1-RELEASE/amd64/Latest/CHECKSUM.SHA256.
    FREEBSD_SHA256="e4ca4db889f8559c9b9dfcacc70405c038476f4b6d41649b152d3809a2ed9e1f"
    ;;
  *)
    echo "No pinned SHA-256 for FreeBSD ${FREEBSD_VERSION}; look up CHECKSUM.SHA256 at https://download.freebsd.org/releases/VM-IMAGES/${FREEBSD_VERSION}-RELEASE/amd64/Latest/CHECKSUM.SHA256 and update this script." >&2
    exit 1
    ;;
esac

# VM disk images and other scratch artifacts go here, outside the checkout. The
# "Copy source to VM" rsync below copies all of "$GITHUB_WORKSPACE/" into the
# guest, so anything left in the checkout gets copied in too; keeping the big
# qcow2 images out of it is the point (issue #5709). vm_key stays in the
# checkout so the later `-i vm_key` ssh steps still find it there.
VM_ARTIFACTS="${RUNNER_TEMP:-$(dirname "$GITHUB_WORKSPACE")}/vm-artifacts"
mkdir -p "$VM_ARTIFACTS"

echo "::group::Free disk space"
sudo rm -rf /usr/share/dotnet
sudo rm -rf /usr/local/lib/android
sudo rm -rf /opt/hostedtoolcache
df -h /
echo "::endgroup::"

echo "::group::Install QEMU"
sudo apt-get update -q
sudo apt-get install -y -q qemu-utils qemu-system-x86 cloud-image-utils expect
sudo chmod 666 /dev/kvm
echo "::endgroup::"

echo "::group::Download FreeBSD image"
bash "$(dirname "$0")/../download-verified.bash" \
  "https://download.freebsd.org/releases/VM-IMAGES/${FREEBSD_VERSION}-RELEASE/amd64/Latest/FreeBSD-${FREEBSD_VERSION}-RELEASE-amd64-BASIC-CLOUDINIT-ufs.qcow2.xz" \
  "$VM_ARTIFACTS/freebsd.qcow2.xz" \
  "$FREEBSD_SHA256"
xz -d "$VM_ARTIFACTS/freebsd.qcow2.xz"
qemu-img resize "$VM_ARTIFACTS/freebsd.qcow2" 60G
echo "::endgroup::"

echo "::group::Prepare VM access"
ssh-keygen -t ed25519 -f vm_key -N ""
PUB_KEY=$(cat vm_key.pub)

# nuageinit seed: SSH key for freebsd, set root password for su access
cat > "$VM_ARTIFACTS/user-data" <<USERDATA
#cloud-config
ssh_authorized_keys:
  - ${PUB_KEY}
chpasswd:
  expire: false
  list:
    - root:ciroot
USERDATA
cat > "$VM_ARTIFACTS/meta-data" <<METADATA
instance-id: freebsd-ci
local-hostname: freebsd-ci
METADATA
cloud-localds "$VM_ARTIFACTS/seed.img" \
  "$VM_ARTIFACTS/user-data" "$VM_ARTIFACTS/meta-data"
echo "::endgroup::"

echo "::group::Boot FreeBSD VM"
qemu-system-x86_64 \
  -machine pc,accel=kvm \
  -cpu Skylake-Server-v4 \
  -smp 4 \
  -m 12G \
  -drive file="$VM_ARTIFACTS/freebsd.qcow2",format=qcow2,if=virtio \
  -drive file="$VM_ARTIFACTS/seed.img",format=raw,if=virtio \
  -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22 \
  -device virtio-net-pci,netdev=net0 \
  -display none \
  -daemonize
echo "::endgroup::"

echo "::group::Wait for VM"
timeout 300 bash -c '
  while ! ssh -o StrictHostKeyChecking=no -o ConnectTimeout=2 -i vm_key -p 2222 freebsd@localhost true 2>/dev/null; do
    sleep 2
  done
'
echo "SSH available"
echo "::endgroup::"

echo "::group::Install build dependencies"
# scp a script into the VM and run it as root via expect+su. The old expect
# block ran pkg install inline and only waited for the shell prompt, so a
# failed install (missing packages, broken catalogue) went undetected. With
# a script, set -e propagates the failure through expect's exit code.
cat > "$VM_ARTIFACTS/install-deps.sh" <<'INSTALLDEPS'
#!/bin/sh
set -e
install_packages() {
  pkg install -y cmake-core gmake libunwind git python3 rsync doas valgrind
}
if ! install_packages; then
  echo "Package install failed; forcing catalogue update and retrying..."
  pkg update -f
  install_packages
fi
echo 'permit nopass freebsd' > /usr/local/etc/doas.conf
INSTALLDEPS
scp -o StrictHostKeyChecking=no -i vm_key -P 2222 \
  "$VM_ARTIFACTS/install-deps.sh" freebsd@localhost:/tmp/install-deps.sh
expect <<'EXPECT'
set timeout 600
spawn ssh -o StrictHostKeyChecking=no -i vm_key -p 2222 -t freebsd@localhost "su -m root -c 'sh /tmp/install-deps.sh'"
expect {
  "Password:" { send "ciroot\r" }
  timeout { puts "Timeout waiting for password prompt"; exit 1 }
}
expect {
  "su: Sorry" { puts "su failed - wrong password or nuageinit didn't set it"; exit 1 }
  timeout { puts "Timeout during install-deps.sh"; exit 1 }
  eof {}
}
lassign [wait] pid spawnid os_flag value
if {$os_flag == 0} {
  exit $value
} else {
  exit 1
}
EXPECT
echo "::endgroup::"

echo "::group::Copy source to VM"
rsync -az -e "ssh -o StrictHostKeyChecking=no -i vm_key -p 2222" \
  "$GITHUB_WORKSPACE/" freebsd@localhost:/home/freebsd/ponyc/
echo "::endgroup::"

echo "::group::List files in VM"
ssh -o StrictHostKeyChecking=no -i vm_key -p 2222 freebsd@localhost <<'EOF'
ls -la /home/freebsd/ponyc/
EOF
echo "::endgroup::"
