# Installing Pony

Prebuilt Pony binaries are available on a number of platforms. They are built using a very generic CPU instruction set and as such, will not provide maximum performance. If you need to get the best performance possible from your Pony program, we strongly recommend [building from source](BUILD.md).

## Linux

Prebuilt Linux packages are available via [ponyup](https://github.com/ponylang/ponyup) for Glibc and musl libc based Linux distribution. You can install nightly builds as well as official releases using ponyup.

If you are running on a supported Linux platform, ponyup should correctly select it so long as you have `cc` and `lsb_release` installed.

If we aren't creating packages for your distribution and you would like us to, please stop by the [release stream](https://ponylang.zulipchat.com/#narrow/stream/190364-release) in the [ponylang Zulip](https://ponylang.zulipchat.com) to discuss adding support. Please note, we are almost assuredly going to ask you to help support your distribution.

At the moment, we support all supported LTS Ubuntu versions and any distributions built on top of Ubuntu (like Linux Mint and Pop!_OS). Additionally, we support Debian 13 and recent Alpine Linux releases.

### Install the latest release

```bash

ponyup update ponyc release
```

### Linux additional requirements

On Debian, Ubuntu, and distributions based on them, install `gcc`. ponyc's own binaries need `libatomic` to start, and the programs ponyc builds link against gcc's runtime libraries (`libgcc`, `libgcc_s`, and `libatomic`). Installing `gcc` installs those along with `libc6-dev`, the C library development package. `libc6-dev` alone isn't enough.

On Alpine, install `gcc` and `musl-dev`. ponyc's own binaries need `libgcc_s` to start, and the programs ponyc builds link against gcc's runtime libraries (`libgcc`, `libgcc_s`, and `libatomic`) and the C library's startup files. Installing `gcc` installs gcc's runtime libraries, but on Alpine it doesn't install `musl-dev`, the C library development package.

ponyc bundles its own linker and doesn't run a C compiler. It links your program against the system C library and its CRT startup objects, plus gcc's runtime libraries.

## macOS

Prebuilt macOS packages are available for macOS via [ponyup](https://github.com/ponylang/ponyup). You can also install nightly builds using ponyup.

To install the most recent ponyc on macOS:

```bash
ponyup update ponyc release
```

### macOS additional requirements

ponyc bundles its own linker but uses the macOS SDK that ships with the Xcode Command Line Tools to find the system libraries it links your program against. If you don't already have them installed, run:

```bash
xcode-select --install
```

The full Xcode install also satisfies this requirement.

## Windows

To use ponyc on Windows, install one of:

- Visual Studio 2022 or 2019 (available [here](https://www.visualstudio.com/vs/community/))
- Microsoft C++ Build Tools (available [here](https://visualstudio.microsoft.com/visual-cpp-build-tools/))

When installing either, select the `Desktop Development with C++` workload along with the latest `Windows 11 SDK (11.x.x.x) for Desktop` individual component. ponyc bundles its own linker but links your program against the Windows SDK (UCRT, kernel32) and MSVC runtime libraries from this install.

You also need an SSL library built for MSVC. Add its `lib` directory to your `LIB` environment variable using Advanced System Settings->Environment Variables.

Once you have installed the prerequisites, you can get prebuilt release or nightly builds via [ponyup](https://github.com/ponylang/ponyup).  To install the most recent ponyc on Windows:

```pwsh
ponyup update ponyc release
```

For a manual installation, download the Windows ZIP for your architecture from the [latest ponyc release](https://github.com/ponylang/ponyc/releases/latest): `ponyc-x86-64-pc-windows-msvc.zip` for x86-64 or `ponyc-arm64-pc-windows-msvc.zip` for ARM64. Extract the archive to a convenient location. The `bin` directory contains `ponyc.exe`. To make `ponyc.exe` globally available, add the `bin` directory to your `PATH` either by using Advanced System Settings->Environment Variables to extend `PATH` or by running this in PowerShell: `[Environment]::SetEnvironmentVariable('Path', [Environment]::GetEnvironmentVariable('Path', 'User') + ';<directory you extracted to>\bin', 'User')`
