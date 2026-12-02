FROM ubuntu:24.04

LABEL org.opencontainers.image.source="https://github.com/ponylang/ponyc"

# Keep annoying tzdata prompt from coming up
# Thanks cmake!
ENV DEBIAN_FRONTEND=noninteractive
ENV DEBCONF_NONINTERACTIVE_SEEN=true

RUN apt-get update \
  && apt-get install -y --no-install-recommends \
  apt-transport-https \
  build-essential \
  clang \
  cmake \
  git \
  libclang-rt-dev \
  lldb \
  make \
  xz-utils \
  zlib1g-dev \
  curl \
  python3-pip \
  wget \
  libssl-dev \
  systemtap-sdt-dev \
 && rm -rf /var/lib/apt/lists/* \
 && apt-get -y autoremove --purge \
 && apt-get -y clean

ARG TARGETARCH
RUN CLOUDSMITH_UPLOADER_VERSION="0.3.0" \
  && ARCH="${TARGETARCH:-$(uname -m)}" \
  && case "${ARCH}" in \
       arm64|aarch64) \
         UPLOADER_ARCH="arm64"; \
         UPLOADER_SHA512="910439558f8030cea82cc84c5a8798ca1e0cf5442fa4b94b1089acfeb83438a0237b370a1bac07d584b64a0e4a30cb404f3c8b2721ada8097e6ecc037ec47659"; \
         ;; \
       amd64|x86_64) \
         UPLOADER_ARCH="x86-64"; \
         UPLOADER_SHA512="2ffb5f964f275d36d02714d566d3bbbfab4ac3775535ad5a14d0329e3d4cf80e1efda93408caa9dc519267f7645221d34aaeee29a0150821f5bf50703e651f9b"; \
         ;; \
       *) \
         echo "Unsupported TARGETARCH: ${ARCH}" >&2; \
         exit 1; \
         ;; \
     esac \
  && curl -fsSL --connect-timeout 30 --speed-limit 1024 --speed-time 60 \
       --retry 5 --retry-delay 5 --retry-all-errors \
       -o /tmp/cloudsmith-uploader.tar.gz \
       "https://github.com/ponylang/cloudsmith-uploader/releases/download/${CLOUDSMITH_UPLOADER_VERSION}/cloudsmith-uploader-${UPLOADER_ARCH}-unknown-linux.tar.gz" \
  && printf '%s  /tmp/cloudsmith-uploader.tar.gz\n' "${UPLOADER_SHA512}" | sha512sum -c - \
  && tar -xzf /tmp/cloudsmith-uploader.tar.gz -C /usr/local --strip-components=1 \
  && rm -f /tmp/cloudsmith-uploader.tar.gz

# needed for GitHub actions
RUN git config --global --add safe.directory /__w/ponyc/ponyc

# add user pony in order to not run tests as root
RUN useradd -u 1001 -ms /bin/bash -d /home/pony -g root pony
USER pony
WORKDIR /home/pony
