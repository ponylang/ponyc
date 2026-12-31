# The libs cache

ponyc vendors LLVM, LLD, and clang, and building them from source takes hours.
CI stores `build/libs`, including the compiler-rt builtins sources, as a GHCR OCI artifact.

None of that caching lives in the build. `cmake -P lib/build-libs.cmake` knows
only how to *build* libs. Every bit of cache logic lives in the scripts in this
directory, which sequence the cache primitives around that build command.

There are two caches: a **main cache** (`ponyc-libs-cache/`) that only the
warmer writes, and a **branch cache** (`ponyc-branch-libs-cache/`) that PR and
branch builds write so a build isn't repeated and can later be promoted into the
main cache.

## The scripts

Thin entry points:

- `oci_libs_cache.py` — push/pull/exists primitives for the main cache (registry
  v2 API).
- `branch_libs_cache.py` — the same primitives for the branch cache.
- `promote_libs_cache.py` — copies a branch-cache artifact into the main cache at
  the same tag (`registry.copy`).
- `resolve_libs_cache.py` — the consumer and warmer orchestration the workflows
  call.
- `pr_libs_cache.py` — the PR-job orchestration.
- `prune_libs_cache.py`, `prune_branch_libs_cache.py`, `clear_libs_cache.py` —
  retention.

Shared support library, imported by the above so there is one definition rather
than copies to keep in sync:

- `registry.py` — the registry-v2 client (`request`, auth, blobs, manifest,
  archive, `copy`, `derive_platform`, `IMAGE_RE`, `repo_root`).
- `ghpackages.py` — GitHub Packages REST plumbing (`gh_request`, `paginate`,
  `encode`).
- `cache_arch.py` — arch normalization.
- `common.py` — `die`/`info`, the orchestrator helpers, and the shared entry-script
  path constants (`MAIN_CACHE`, `BRANCH_CACHE`, `PROMOTE`).

So `oci_libs_cache.py` and `branch_libs_cache.py` are little more than a
`NAMESPACE`, a `cache_package`, and a `main` that calls `registry.dispatch`;
`promote_libs_cache.py` resolves both namespaces and calls `registry.copy`. A
change to builder-image naming is a one-place edit in `registry.py`.

## Package naming and cache identity

The full package name is assembled in one place, `cache_package()`, as
`ponyc-libs-cache/<platform>-<arch>`. The tag starts with the `hashFiles`
content hash. On Windows, `cache_args()` appends `-msvc<version>` when
it detects the MSVC toolchain version. This keeps runners with different
MSVC versions from sharing incompatible LLVM libraries.

The `ponyc-libs-cache/` path namespace keeps these packages apart from the
distributable containers (which use `nightly/` and `releases/`) and fences the
globs that retention and clear match on.

`<platform>` is either the builder image's name and date, derived by
`derive_platform` for container jobs that pass `--image`, or a literal label
passed with `--platform` (a bare label like `x86-macos-15-intel`; the script adds
the namespace and the arch, so workflows pass the label alone).

`<arch>` comes from `platform.machine()` on the build machine, normalized to one
canonical spelling per ISA by `cache_arch.canonical` (`amd64` becomes `x86_64`,
`aarch64` becomes `arm64`). An unrecognized arch is a hard error rather than a
silent passthrough — add it to `ARCH_ALIASES` deliberately. Normalization is
essential twice over:

1. Both the x86-64 and the arm64 warmer jobs build libs in each multi-arch
   builder image, under the same image reference. Without the arch component
   the two jobs would push to the same `package:tag` and clobber each other, and
   an arm64 consumer would then pull x86-64 libs.
2. The same ISA is spelled differently across operating systems — Linux says
   `x86_64` where FreeBSD and OpenBSD say `amd64`. The BSD warmer's host-side
   existence check runs on the Linux runner while the push happens inside the VM,
   so the two must canonicalize to the same name or the host could never see what
   the VM wrote.

Normalization doesn't help when host and VM are different ISAs. The i386 VM
reports `i686` while the x86_64 runner that checks for its package reports
`x86_64`. `package-name`, `exists`, and `promote_libs_cache.py` take `--arch`;
`pull` and `push` run in the VM and don't accept it. The host-side i386 steps go
through `.ci-scripts/linux32/i386-libs-cache.bash` (`exists-main`,
`exists-branch`, `promote`), which supplies the label, `LIBS_PLATFORM` in
`i386-alpine.env`, and `--arch i686`.

Changing an ISA's canonical spelling — or any part of the package-name shape —
renames the package. The old-named main-cache artifacts are then orphaned, and
`prune` (which keeps N *per package*) never reclaims a package that stopped
receiving versions. Run `clear-libs-cache.yml` once to delete the strays. The
branch cache heals itself, because its retention is age-based; the main cache
does not.

## The main cache

`update-lib-cache.yml`, the warmer, is the **only writer of the main cache**, and
it runs on push to main. On a miss it first tries to promote a matching
branch-cache artifact with `promote_libs_cache.py` — a registry copy that reuses
a build some PR or ad-hoc dispatch already made — and cold-builds only when there
is none.

Every other workflow pulls or builds. So the warmer's jobs must cover **every
platform and label any consumer pulls**: a consumer whose builder image or runner
label the warmer doesn't build gets a miss on every run. When you add a libs
consumer, or a new platform to an existing one, add the matching platform to the
warmer, in the right stage.

### The warmer's three stages

A cold push — an LLVM-input change, when every platform cold-builds at once —
would otherwise saturate the org-wide runner pool with rarely-used builds ahead
of the most-used caches. So the build-outs run in three sequential stages:

1. **PR platforms** (`x86_64-linux-pr` and `x86_64-windows`) start immediately.
2. **Release and nightly platforms** (`x86_64-linux-release`, `arm64-linux`,
   `x86_64-macos`, `arm64-macos`, and `arm64-windows`) cover
   the remaining caches that `release.yml` and `nightlies.yml` pull.
3. **Everything else** (`x86_64-linux-other`, which is fedora plus the cross
   image; `freebsd`; `openbsd`; `dragonflybsd`; `i386-linux`; `nixos-linux`) —
   tier2, tier3, and weekly-only platforms.

Those last seven builds — the two `x86_64-linux-other` matrix legs, the four
VMs (three BSD, one i386 Linux), and the NixOS container — each take two to
three hours, so stage 3 is capped at two running at once: all five
non-container-leg jobs `needs:` `x86_64-linux-other` so they never overlap the
container legs, `dragonflybsd` also `needs:` `freebsd`, `i386-linux` also
`needs:` `openbsd`, and `nixos-linux` also `needs:` `dragonflybsd`. Removing
any one of those re-opens the stage to more than two. `x86_64-linux-other` also
carries `max-parallel: 2`, which keeps its legs at two if more are added.

Each later stage `needs:` only the prior stage's *fast* jobs, Linux and macOS,
and never Windows — a Windows build kicks off in its stage but must never gate
the next one, because it is the slowest. Stage jobs carry `if: ${{ !cancelled()
}}`, so a prior-stage build *failure* delays the later stages without cancelling
them.

A new platform goes in the earliest stage that pulls it. The x86-64 Linux builds
are split across three jobs (`-pr`, `-release`, `-other`) because `needs:` is
job-level rather than matrix-entry-level and those builder images span all three
stages; keep each image in exactly one of the three.

### Consumers that never cold-build

The stress-test workflows (`stress-test-*.yml`), `ponyc-daily-checks.yml`,
`ponyc-tier2.yml`, and `ponyc-tier3.yml` choose their mode by whether the code
under test is main. The step's branch check is `github.event_name == 'workflow_dispatch' && <ref> != 'main'`,
where `<ref>` is the dispatch input: `inputs.ref` for daily, tier2, and tier3,
`github.event.inputs.sha` for stress. Both default to `main`, and a scheduled run
has neither, so it counts as on-main.

**On main** — a scheduled run, or a dispatch left on `main` — they pass
`--require-cache-hit --skip-on-miss` and never cold-build. A miss writes the
`.libs-cache-miss` marker and exits 0. The build and test steps skip when the
marker is present. The job passes without a Zulip failure alert. This is
deliberate: the warmer owns main, and the stress tests run at
staggered times that overlap an empty or refilling cache, so a scheduled miss is
expected rather than a coverage bug.

**Off main** — a manual `workflow_dispatch` of a branch — they run in consumer
mode with `--branch-cache -- cmake … -P lib/build-libs.cmake`. That pulls main,
then the branch cache, and on a total miss builds LLVM and pushes the branch
cache, exactly as a PR does, so a manual test of an LLVM change isn't blocked and
a re-dispatch of the branch reuses the build. This is why these workflows hold
`packages: write` rather than `packages: read`.

Most Bash and sh steps set the flags in `LIBS_MODE` and the build command in
`LIBS_BUILD`. They set the build command only for runs off main. The Tier 2
arm64 macOS job sets Bash argument arrays based on `LIBS_OFF_MAIN`. PowerShell cannot word-split a variable's value,
so the Windows sites spell the two modes out under a literal `if
($env:LIBS_OFF_MAIN -eq 'true')`. The marker is written to `GITHUB_WORKSPACE` —
falling back to the working directory, which is the workspace mount for the
arm64-linux docker-in-docker jobs — so the host-side `hashFiles` gate sees it.

A registry error (auth failure, GHCR outage, network timeout) is distinct from a
miss. `--skip-on-miss` only writes the marker on a definite miss (exit
`EXIT_MISS`); any other nonzero exit is an error and fails the step, so broken
credentials, a GHCR outage, or a malformed registry response surfaces as a red
job rather than a silent green skip. The same distinction applies to the BSD
and i386 VM `Check libs cache` steps in `ponyc-tier3.yml`: an error on `exists`
fails the step instead of writing the marker.

The accepted tradeoff: a permanent gap in the warmer's coverage is no longer
surfaced loudly by these jobs on main, since a scheduled miss just skips. For
x86-64 Linux glibc and x86-64 Windows, PR jobs build LLVM from source if
they miss both caches. Fork PRs can use only the main cache.
Every other platform's remaining consumers
either skip on a miss or cold-build without failing, so a gap there shows only
as skipped steps or slower scheduled builds. The daily, tier2, and tier3 `Send alert on
failure or cancellation` steps fire on `failure()` for any run. A job that hits
its time limit ends cancelled, not failed, so the steps also fire on
`cancelled()`, but only for a scheduled run. An on-main skip never fails, so it
stays silent. A manual-run build or test failure still alerts, but a manual run
that times out or is cancelled stays silent.

The weekly checks' `i386_gcc` job never builds LLVM, on main or off it. It
restores the i686 libs that the i386 VM builds and pushes
(`alpine<release>-i686`) with `--require-cache-hit --skip-on-miss
--branch-cache`, so no i686 LLVM built outside that VM reaches either cache. On
a miss its build step is skipped. A dispatch of a branch that changes the libs
inputs gets a miss unless a run that pushes the branch cache for that libs tag,
such as a tier3 dispatch of the branch, ran first.

### Builder images and the VMs

The container-platform name is derived from the builder image reference by
`IMAGE_RE` (via `derive_platform`) in `registry.py`. The contract is
`ghcr.io/ponylang/ponyc-ci-<name>:<YYYYMMDD>`; a builder image whose name or tag
breaks that format fails the step loudly. Update `IMAGE_RE` if the naming
convention changes.

The VMs have no builder image, so they use explicit per-version labels
(`freebsd-15.1`, `openbsd-7.9`, `dragonfly-6.4.2`, `alpine3.24`). The warmer
boots those VMs to build and push; the `ponyc-tier3.yml` VM jobs pull, and each
threads `GITHUB_TOKEN` into the VM over ssh, like every other consumer. The
weekly checks' `i386_gcc` job also pulls the i386 libs, from a container.

VM provisioning is shared, not duplicated: both workflows call
`.ci-scripts/bsd/{freebsd,openbsd,dragonfly}-provision.bash` or
`.ci-scripts/linux32/i386-provision.bash` from a single `Provision VM` step.
Those scripts free disk, install QEMU, download the image (for i386, Alpine's
netboot kernel and initramfs), boot the VM, install dependencies, and rsync the
checkout in. DragonFly's script shells out to
`.ci-scripts/bsd/dfly_configure_vm.py`, the QEMU `sendkey` console automation,
which reads the ssh public key from `PUB_KEY`. Change VM setup in the script, not
in two copies of YAML. `freebsd-provision.bash` takes `FREEBSD_VERSION` and
installs `doas` plus a `doas.conf` unconditionally — it is harmless to the warmer
and simplifies any operation that needs root in the VM.

The in-VM libs handling is shared per platform the same way the provisioning is.
Both workflows call `.ci-scripts/bsd/{freebsd,openbsd,dragonfly}-libs-cache.bash <operation>`
or `.ci-scripts/linux32/i386-libs-cache.bash <operation>` for the restore and
build/push steps, rather than each job embedding its own inline `ssh`
remote-exec. Each BSD script holds its platform's ssh options, VM user, repo
directory, build environment, compiler flags, and build-tree cleanup; for i386
the ssh options and VM user are in the `ponyc-i386-vm` host alias that
`i386-provision.bash` writes, and `i386-libs-cache.bash` also has host-side
operations and a `check-32bit` operation.
The `<operation>` — one of `restore`, `build-push-branch`, `build-push-main` —
selects the libs-cache restore (main first, then the branch cache), the
branch-cache build and push (tier3, off main), or the main-cache build and push
(the warmer).

Both sets of scripts are file-based, so Super-Linter's shellcheck covers them,
which it could not do for the embedded `run:` blocks they replaced.
`dfly_configure_vm_test.py` guards the `KEYMAP` de-escaping, the
`DFLY_MONITOR_SOCK` monitor-socket path contract with `dragonfly-provision.bash`,
and the console reset that lets a re-typed configure attempt start from a clean
prompt.

The two callers differ only in how they invoke the script.

The **warmer** runs a host-side `oci_libs_cache.py exists` check, then a
host-side promote step (`branch_libs_cache.py exists`, then
`promote_libs_cache.py`, with no VM boot) that reuses a branch artifact if one
exists. It gates the `Provision VM` step and the terminal build-and-push step on
`if: steps.check.outputs.hit != 'true' && steps.promote.outputs.promoted !=
'true'`, so a main hit or a successful promote skips the QEMU boot entirely. A
promote failure is non-fatal: `promoted=false` falls through to the VM build. The
job still *succeeds* with those steps skipped rather than failed, which keeps
`prune`'s `needs:` satisfied.

**tier3** also gates the QEMU boot on a host-side cache check, and like its
container legs it splits on main versus off main. The host-side `Check libs cache`
step (`id: check`) sets a `hit` output and, on main only, writes the
`.libs-cache-miss` marker on a miss, so `Provision VM` and everything after it
skip and a scheduled miss skips the VM entirely instead of cold-building. Off
main it never writes the marker: a main-cache hit, or a branch-cache hit, sets
`hit=true`; a total off-main miss sets `hit=false`. The in-VM steps then gate on
that output. `Restore libs` (`hit == 'true'`) pulls with `--require-cache-hit
--branch-cache` and does not build. `Build libs` (`hit == 'false'`) builds LLVM in
the VM and pushes the branch cache with `branch_libs_cache.py push`, mirroring the
warmer's in-VM build but writing the branch cache rather than main. So off main,
tier3 does capture VM builds to the branch cache, and a re-dispatch of the same
branch reuses them. This is why tier3 holds `packages: write`.

### Retention and clearing

The warmer's `prune` job runs `prune_libs_cache.py --keep 2`, keeping the two
newest versions **per package**. The platform lives in the package name rather
than the tag, so keep-N counts per platform; moving the platform into the tag
would let keep-N delete live artifacts belonging to other platforms.

`clear-libs-cache.yml` and `clear_libs_cache.py` are the escape hatch. They
whole-package-delete every `ponyc-libs-cache/*` package (REST API, with `/`
encoded as `%2F`) and re-dispatch the warmer. Because the tag is a content hash,
there is no "touch to expire" — deletion is the only way to invalidate. The clear
workflow also needs `actions: write` for the re-warm dispatch.

### Why deletion needs two tokens

Each token can only do the half its scope allows. The org-level
`PONYLANG_MAIN_READ_PACKAGE_TOKEN` (a classic PAT with `read:packages`) is the
only one that can **enumerate** the org's packages — the repo-scoped
`GITHUB_TOKEN` gets a 400 on the org package-list endpoint. But only
`GITHUB_TOKEN` (with `packages: write`) can **delete** these packages, because
they are repo-scoped, so the org PAT gets a 404 on the delete regardless of its
scopes.

So `clear_libs_cache.py` and `prune_libs_cache.py` list with
`PONYLANG_MAIN_READ_PACKAGE_TOKEN` and delete with `GITHUB_TOKEN`, and both
workflows pass both secrets. This split is also why retention is a custom script
rather than `snok/container-retention-policy`, which takes one token and cannot
enumerate-and-delete here.

## The branch cache

The branch cache is a separate cache with its own namespace,
`ponyc-branch-libs-cache/<platform>-<arch>`, its own push/pull script
(`branch_libs_cache.py`), and its own retention (`prune_branch_libs_cache.py`).

It is tag-addressable: the package name is just the platform and arch, and the
tag follows the same rules as the [main cache](#package-naming-and-cache-identity).
Only the namespace prefix differs. There is no `-pr<N>`
component. That earlier partitioning is gone because it did no correctness work,
and dropping it buys free cross-PR and cross-tier dedup — two builds that share a
tag share identical content. It also means the warmer can construct the name by
hand and find a promotable artifact with a single `exists` HEAD request, with no
enumeration.

The cache exists so that a build which changes an LLVM-determining input — a
non-fork PR, or an ad-hoc `workflow_dispatch` of weekly on a branch — builds LLVM
once and reuses it on later runs instead of cold-building every time, and so that
the warmer can promote that build into the main cache after merge rather than
rebuilding.

**Writers**: PR jobs (`pr_libs_cache.py`, non-fork only) and the weekly checks'
jobs (`resolve_libs_cache.py --branch-cache`), except `i386_gcc`, always push it.
daily, tier2, tier3, and stress push it too, but only off main — a manual
`workflow_dispatch` of a branch. Those workflows have no `pull_request` trigger,
so the pusher is always repo-authorized.

The warmer **reads** the branch cache, in order to promote, but never pushes a
branch package. Promotion writes only the main cache, which keeps the warmer the
main cache's sole writer. The branch scripts do not import the main cache's
scripts, and the main `ponyc-libs-cache` is always the source of truth.

### pr_libs_cache.py

`pr_libs_cache.py` owns the PR-job flow, and `resolve_libs_cache.py`'s
`--branch-cache` consumer mode does the same for the tier jobs. Both just sequence
the existing cache primitives around the build command the workflow hands them
after `--`. There are two modes:

- **Consumer mode** (the default): check main, then (with `--branch-cache`) check
  the branch via `pull`, which downloads the blob on a hit; on a miss, run the
  build; then (with `--branch-cache`) push the branch cache on a best-effort
  basis. A push failure logs a warning and degrades to "rebuild next run" rather
  than failing the job.
- **Ensure mode** (`--ensure`): the same sequence, but it checks via the `exists`
  subcommand — no blob download, since the job only needs to know *whether* to
  build — and a branch push failure hard-fails the job, so a registry write
  problem surfaces here instead of leaving each consumer to cold-build. `--ensure`
  requires `--branch-cache`.

The `exists` subcommand lives in both `oci_libs_cache.py` and
`branch_libs_cache.py`. It checks the manifest only, with no blob download. It
exits 0 when present and `EXIT_MISS` (4, set in `common.py`) on a definite miss:
a manifest 404, or a 401/403 when no `GITHUB_TOKEN` is set, since an anonymous
token can't tell a private package from a missing one. Any other exit code is an
error: the scripts exit 3 for the errors they detect (auth failure, network
error, 5xx, bad input), and Python exits 1 when a script raises an exception it
doesn't handle, such as on a registry response that isn't JSON or an archive
that won't extract. `pull` uses the same exit codes. The miss code is 4 rather
than 1 so that a crash can't be read as a miss. Callers branch on three
outcomes: a miss triggers a build or a skip, an error fails the step or prints a
warning (see below). The Python callers compare against `common.EXIT_MISS`; the
workflow steps that call `exists` from shell read it into `$miss` first, and
`miss_code_callers_test.py` checks that they do.

A main-cache hit short-circuits before any push, so the warmer stays the only
pusher to `ponyc-libs-cache`.

### How pr.yml drives it

For PRs from the same repository, `maybe-build-ubuntu` and
`maybe-build-windows` run `pr_libs_cache.py --ensure` once per platform
that the PR needs. Each build waits only for its own platform's
preparation job. This avoids building LLVM several times when multiple
jobs need the same libraries.

### Fork safety

`--branch-cache` is gated to non-fork in the workflow expression itself. An
Ubuntu consumer's `LIBS_BRANCH_CACHE` environment variable is
`${{ github.event.pull_request.head.repo.full_name == github.repository && '--branch-cache' || '' }}` — the
flag for a non-fork, empty for a fork, which suppresses the branch pull and push.
Each Ubuntu consumer's `run:` line references it **unquoted** (`$LIBS_BRANCH_CACHE`), so
a fork's empty value disappears rather than being passed as a stray empty
argument. Quoting it would break forks: argparse would see an empty positional
and exit 2.

PowerShell passes an empty string as an argument. The Windows job puts
the same expression directly in the command so that GitHub Actions omits
the flag entirely for forks.

Both preparation jobs skip fork PRs, so they pass `--branch-cache` literally.
`--branch-cache` is a boolean, and it is the only
non-fork signal the script reads; it carries no PR number, because the cache is
tag-addressable.

`pr.yml` carries `permissions: packages: write` for the non-fork branch push. A
fork's `pull_request` token is read-only regardless. **Never** switch this to
`pull_request_target` — that would hand fork code a write token.

### Branch-cache retention

Retention is age-based, and deliberately different from the main cache's keep-N.
`prune-branch-libs-cache.yml` (a daily `schedule` plus `workflow_dispatch`) runs
`prune_branch_libs_cache.py`, which deletes branch-cache artifacts older than two
weeks and drops a package once all of its versions are stale — a platform that
stopped receiving builds, such as a retired builder image. The per-platform
packages are long-lived now, not per-PR, and keep-N would never delete an idle
package; hence a separate script.

It uses the same two-token split as the main retention: enumerate with
`PONYLANG_MAIN_READ_PACKAGE_TOKEN`, delete with `GITHUB_TOKEN`. It enumerates and
deletes only within `ponyc-branch-libs-cache/`, so it cannot touch the main cache.
Likewise the main cache's `prune_libs_cache.py` filters on `ponyc-libs-cache/` and
never sees branch packages, so the two prunes cannot cross.

There is no clear or escape-hatch workflow for the branch cache. The age-based
prune is the only reclaim.
