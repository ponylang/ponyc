#!/usr/bin/env python3
"""Self-contained tests for cloudsmith-uploader installation and workflow hardening.

Runtime cases run install-cloudsmith-uploader.bash against a local HTTP server
with isolated TMPDIR and INSTALL_DIR directories. Repository contract checks
verify pinned versions, SHA-512 digests, and secret passing across workflows,
scripts, and builder Dockerfiles.

Run: python3 .ci-scripts/install_cloudsmith_uploader_test.py
Exits 0 if every check passes, 1 otherwise.
"""
import glob
import http.server
import io
import os
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import threading

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(HERE)
INSTALL_SCRIPT = os.path.join(HERE, "install-cloudsmith-uploader.bash")
WIN_INSTALL_SCRIPT = os.path.join(HERE, "windows-install-cloudsmith-uploader.ps1")
WORKFLOWS_DIR = os.path.join(REPO_ROOT, ".github", "workflows")
DOCKERFILES_DIR = os.path.join(REPO_ROOT, ".ci-dockerfiles")

VERSION = "0.3.0"
MACOS_TRIPLES = ("arm64-apple-darwin", "x86-64-apple-darwin")

PROXY_VARS = (
    "http_proxy",
    "HTTP_PROXY",
    "https_proxy",
    "HTTPS_PROXY",
    "all_proxy",
    "ALL_PROXY",
)
CURL_OVERRIDE_VARS = (
    "CURL_RETRY",
    "CURL_RETRY_DELAY",
    "CURL_CONNECT_TIMEOUT",
    "CURL_SPEED_LIMIT",
    "CURL_SPEED_TIME",
)

FAILURES = []


def check(label, got, want):
    if got != want:
        FAILURES.append(f"{label}: got {got!r}, want {want!r}")


def build_uploader_tarball(binary_bytes, member_path=None):
    """Build a tar.gz containing a binary entry with non-executable 0644 mode."""
    if member_path is None:
        member_path = f"{VERSION}/bin/cloudsmith-uploader"
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w:gz") as tf:
        info = tarfile.TarInfo(name=member_path)
        info.size = len(binary_bytes)
        info.mode = 0o644
        tf.addfile(info, io.BytesIO(binary_bytes))
    return buf.getvalue()


def parse_pinned_macos_digests():
    """Read the pinned SHA-512 digest for each macOS triple from the bash script."""
    with open(INSTALL_SCRIPT, encoding="utf-8") as f:
        text = f.read()
    digests = {}
    for triple in MACOS_TRIPLES:
        pattern = (
            rf"^\s*{re.escape(triple)}\)\s*\n"
            r"(?:\s*#.*\n)*"
            r'\s*expected_sha512="([0-9a-fA-F]{128})"'
        )
        match = re.search(pattern, text, re.MULTILINE)
        if match:
            digests[triple] = match.group(1)
    return digests


class StubServer:
    """Local HTTP server recording requests and serving controlled responses."""

    def __init__(self, routes):
        self.routes = routes
        self.lock = threading.Lock()
        self.counts = {}
        self.total_requests = 0
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                return

            def do_GET(self):
                with outer.lock:
                    outer.total_requests += 1
                    n = outer.counts.get(self.path, 0) + 1
                    outer.counts[self.path] = n

                spec = outer.routes.get(self.path)
                if spec is None:
                    body = b"not found\n"
                    self.send_response(404)
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                    return

                status, body = spec(n)
                self.send_response(status)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.server.daemon_threads = True
        self.port = self.server.server_address[1]
        self.thread = threading.Thread(
            target=self.server.serve_forever,
            kwargs={"poll_interval": 0.01},
            daemon=True,
        )

    def __enter__(self):
        self.thread.start()
        return self

    def __exit__(self, exc_type, exc, tb):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)

    def base_url(self):
        return f"http://127.0.0.1:{self.port}"

    def count(self, path):
        with self.lock:
            return self.counts.get(path, 0)

    def total_count(self):
        with self.lock:
            return self.total_requests


def make_stub_sha512sum_bin(parent_dir):
    """Create a restricted PATH directory with a recording sha512sum stub."""
    bin_dir = os.path.join(parent_dir, "bin")
    os.mkdir(bin_dir)
    for tool in (
        "bash",
        "chmod",
        "cp",
        "curl",
        "dirname",
        "gzip",
        "mkdir",
        "mktemp",
        "mv",
        "rm",
        "tar",
    ):
        found = shutil.which(tool)
        if found:
            os.symlink(found, os.path.join(bin_dir, tool))
    stub = os.path.join(bin_dir, "sha512sum")
    with open(stub, "w", encoding="utf-8") as f:
        f.write(
            "#!/bin/sh\n"
            "while IFS= read -r line; do\n"
            "  printf '%s\\n' \"$line\" >> \"$SHA512_LOG\"\n"
            "done\n"
            "exit 0\n"
        )
    os.chmod(stub, 0o755)
    return bin_dir


def run_installer(args, base_url, install_dir, tmp_dir, retry=0, retry_delay=1, extra_env=None):
    env = dict(os.environ)
    for var in PROXY_VARS + CURL_OVERRIDE_VARS:
        env.pop(var, None)
    env["NO_PROXY"] = "127.0.0.1"
    env["POSIXLY_CORRECT"] = "1"
    env["CLOUDSMITH_UPLOADER_BASE_URL"] = base_url
    env["INSTALL_DIR"] = install_dir
    env["TMPDIR"] = tmp_dir
    env["CURL_RETRY"] = str(retry)
    env["CURL_RETRY_DELAY"] = str(retry_delay)
    if extra_env:
        env.update(extra_env)
    return subprocess.run(
        ["bash", INSTALL_SCRIPT, *args],
        env=env,
        capture_output=True,
        text=True,
        timeout=15,
    )


def test_invalid_arguments_and_paths_fail_before_network():
    with StubServer({}) as srv:
        with tempfile.TemporaryDirectory() as root:
            install_dir = os.path.join(root, "install")
            tmp_dir = os.path.join(root, "tmp")
            os.mkdir(install_dir)
            os.mkdir(tmp_dir)
            cases = [
                ("missing arg", [], install_dir, "Usage:"),
                ("empty arg", [""], install_dir, "Usage:"),
                ("too many args", ["arm64-apple-darwin", "extra"], install_dir, "Usage:"),
                ("unknown triple", ["riscv64-unknown-linux"], install_dir, "Unsupported triple"),
                (
                    "missing install dir",
                    ["arm64-apple-darwin"],
                    os.path.join(root, "does-not-exist"),
                    "Install directory does not exist",
                ),
            ]
            file_install_dir = os.path.join(root, "not-a-dir")
            with open(file_install_dir, "w", encoding="utf-8") as f:
                f.write("regular file\n")
            cases.append(
                (
                    "file install dir",
                    ["arm64-apple-darwin"],
                    file_install_dir,
                    "Install directory does not exist",
                )
            )
            dir_target_install = os.path.join(root, "dir-target")
            os.mkdir(dir_target_install)
            os.mkdir(os.path.join(dir_target_install, "cloudsmith-uploader"))
            cases.append(
                (
                    "directory target path",
                    ["arm64-apple-darwin"],
                    dir_target_install,
                    "Install target is a directory",
                )
            )
            for label, args, target_dir, err_substr in cases:
                proc = run_installer(args, srv.base_url(), target_dir, tmp_dir)
                check(f"{label} exit nonzero", proc.returncode != 0, True)
                check(f"{label} stderr mentions {err_substr!r}", err_substr in proc.stderr, True)
            check("invalid args install_dir empty", os.listdir(install_dir), [])
            check("invalid args dir_target untouched", os.listdir(os.path.join(dir_target_install, "cloudsmith-uploader")), [])
            check("invalid args tmp_dir empty", os.listdir(tmp_dir), [])
        check("invalid args zero requests", srv.total_count(), 0)


def test_real_checksum_mismatch_rejects_and_preserves_existing():
    tarball = build_uploader_tarball(b"#!/bin/sh\necho fake\n")
    for triple in MACOS_TRIPLES:
        path = f"/cloudsmith-uploader-{triple}.tar.gz"
        with StubServer({path: lambda _n, b=tarball: (200, b)}) as srv:
            with tempfile.TemporaryDirectory() as root:
                install_dir = os.path.join(root, "install")
                tmp_dir = os.path.join(root, "tmp")
                os.mkdir(install_dir)
                os.mkdir(tmp_dir)

                proc = run_installer([triple], srv.base_url(), install_dir, tmp_dir)
                check(f"{triple} mismatch exit nonzero", proc.returncode != 0, True)
                check(
                    f"{triple} mismatch reports FAILED",
                    "FAILED" in (proc.stdout + proc.stderr),
                    True,
                )
                check(f"{triple} mismatch requested exact url", srv.count(path), 1)
                check(f"{triple} mismatch install_dir empty", os.listdir(install_dir), [])
                check(f"{triple} mismatch tmp_dir empty", os.listdir(tmp_dir), [])

                existing = os.path.join(install_dir, "cloudsmith-uploader")
                original = b"existing-binary\n"
                with open(existing, "wb") as f:
                    f.write(original)
                proc = run_installer([triple], srv.base_url(), install_dir, tmp_dir)
                check(f"{triple} mismatch existing exit nonzero", proc.returncode != 0, True)
                check(
                    f"{triple} mismatch existing reports FAILED",
                    "FAILED" in (proc.stdout + proc.stderr),
                    True,
                )
                check(f"{triple} mismatch existing still present", os.path.exists(existing), True)
                if os.path.exists(existing):
                    with open(existing, "rb") as f:
                        check(f"{triple} mismatch existing preserved", f.read(), original)
                check(f"{triple} mismatch existing install_dir entries", os.listdir(install_dir), ["cloudsmith-uploader"])
                check(f"{triple} mismatch existing tmp_dir empty", os.listdir(tmp_dir), [])


def test_extract_and_install_for_both_macos_triples():
    pinned = parse_pinned_macos_digests()
    for triple in MACOS_TRIPLES:
        check(f"{triple} pinned digest present", triple in pinned, True)
        if triple not in pinned:
            continue
        payload = f"#!/bin/sh\necho {triple}\n".encode("utf-8")
        tarball = build_uploader_tarball(payload)
        path = f"/cloudsmith-uploader-{triple}.tar.gz"
        with StubServer({path: lambda _n, b=tarball: (200, b)}) as srv:
            with tempfile.TemporaryDirectory() as root:
                install_dir = os.path.join(root, "install")
                tmp_dir = os.path.join(root, "tmp")
                os.mkdir(install_dir)
                os.mkdir(tmp_dir)
                log_file = os.path.join(root, "sha512.log")
                bin_dir = make_stub_sha512sum_bin(root)

                proc = run_installer(
                    [triple],
                    srv.base_url(),
                    install_dir,
                    tmp_dir,
                    extra_env={"PATH": bin_dir, "SHA512_LOG": log_file},
                )
                check(f"{triple} install exit", proc.returncode, 0)
                check(f"{triple} install request count", srv.count(path), 1)
                installed = os.path.join(install_dir, "cloudsmith-uploader")
                check(f"{triple} installed binary exists", os.path.exists(installed), True)
                if os.path.exists(installed):
                    with open(installed, "rb") as f:
                        check(f"{triple} installed content", f.read(), payload)
                    mode = stat.S_IMODE(os.stat(installed).st_mode)
                    check(f"{triple} installed mode is 0755", mode, 0o755)
                check(f"{triple} install_dir entries", os.listdir(install_dir), ["cloudsmith-uploader"])
                check(f"{triple} tmp_dir empty", os.listdir(tmp_dir), [])
                if os.path.exists(log_file):
                    with open(log_file, encoding="utf-8") as f:
                        sha_line = f.read().strip()
                    check(
                        f"{triple} verifier received pinned digest",
                        sha_line.startswith(f"{pinned[triple]}  "),
                        True,
                    )
                else:
                    FAILURES.append(f"{triple} sha512sum stub was not invoked")

                # Re-installing over an existing binary replaces it atomically.
                with open(installed, "wb") as f:
                    f.write(b"stale-binary\n")
                proc = run_installer(
                    [triple],
                    srv.base_url(),
                    install_dir,
                    tmp_dir,
                    extra_env={"PATH": bin_dir, "SHA512_LOG": log_file},
                )
                check(f"{triple} overwrite exit", proc.returncode, 0)
                with open(installed, "rb") as f:
                    check(f"{triple} overwrite content", f.read(), payload)
                check(f"{triple} overwrite install_dir entries", os.listdir(install_dir), ["cloudsmith-uploader"])
                check(f"{triple} overwrite tmp_dir empty", os.listdir(tmp_dir), [])


def test_post_download_failures_clean_staged_and_preserve_existing():
    triple = "arm64-apple-darwin"
    path = f"/cloudsmith-uploader-{triple}.tar.gz"
    wrong_layout = build_uploader_tarball(b"#!/bin/sh\necho wrong\n", member_path="0.2.0/bin/cloudsmith-uploader")
    corrupt_tarball = b"not a valid gzip archive"

    for label, archive_bytes in (
        ("wrong layout archive", wrong_layout),
        ("corrupt tarball", corrupt_tarball),
    ):
        with StubServer({path: lambda _n, b=archive_bytes: (200, b)}) as srv:
            with tempfile.TemporaryDirectory() as root:
                install_dir = os.path.join(root, "install")
                tmp_dir = os.path.join(root, "tmp")
                os.mkdir(install_dir)
                os.mkdir(tmp_dir)
                existing = os.path.join(install_dir, "cloudsmith-uploader")
                original = b"keep-existing\n"
                with open(existing, "wb") as f:
                    f.write(original)
                log_file = os.path.join(root, "sha512.log")
                bin_dir = make_stub_sha512sum_bin(root)

                proc = run_installer(
                    [triple],
                    srv.base_url(),
                    install_dir,
                    tmp_dir,
                    extra_env={"PATH": bin_dir, "SHA512_LOG": log_file},
                )
                check(f"{label} exit nonzero", proc.returncode != 0, True)
                check(f"{label} request count", srv.count(path), 1)
                check(f"{label} verifier called", os.path.exists(log_file), True)
                check(f"{label} install_dir has no staged leftover", os.listdir(install_dir), ["cloudsmith-uploader"])
                with open(existing, "rb") as f:
                    check(f"{label} existing preserved", f.read(), original)
                check(f"{label} tmp_dir empty", os.listdir(tmp_dir), [])


def test_http_404_fails_before_checksum_and_retries_recover():
    triple = "arm64-apple-darwin"
    path = f"/cloudsmith-uploader-{triple}.tar.gz"
    payload = b"#!/bin/sh\necho recovered\n"
    tarball = build_uploader_tarball(payload)

    with StubServer({}) as srv:
        with tempfile.TemporaryDirectory() as root:
            install_dir = os.path.join(root, "install")
            tmp_dir = os.path.join(root, "tmp")
            os.mkdir(install_dir)
            os.mkdir(tmp_dir)
            log_file = os.path.join(root, "sha512.log")
            bin_dir = make_stub_sha512sum_bin(root)

            proc = run_installer(
                [triple],
                srv.base_url(),
                install_dir,
                tmp_dir,
                retry=0,
                retry_delay=1,
                extra_env={"PATH": bin_dir, "SHA512_LOG": log_file},
            )
            check("404 exit nonzero", proc.returncode != 0, True)
            check("404 request count", srv.count(path), 1)
            check("404 verifier never called", os.path.exists(log_file), False)
            check("404 install_dir empty", os.listdir(install_dir), [])
            check("404 tmp_dir empty", os.listdir(tmp_dir), [])

    def flaky_response(n):
        if n == 1:
            return (500, b"server error\n")
        if n == 2:
            return (404, b"transient miss\n")
        return (200, tarball)

    with StubServer({path: flaky_response}) as srv:
        with tempfile.TemporaryDirectory() as root:
            install_dir = os.path.join(root, "install")
            tmp_dir = os.path.join(root, "tmp")
            os.mkdir(install_dir)
            os.mkdir(tmp_dir)
            log_file = os.path.join(root, "sha512.log")
            bin_dir = make_stub_sha512sum_bin(root)

            proc = run_installer(
                [triple],
                srv.base_url(),
                install_dir,
                tmp_dir,
                retry=2,
                retry_delay=1,
                extra_env={"PATH": bin_dir, "SHA512_LOG": log_file},
            )
            check("retry recovery exit", proc.returncode, 0)
            check("retry recovery request count", srv.count(path), 3)
            installed = os.path.join(install_dir, "cloudsmith-uploader")
            check("retry recovery binary exists", os.path.exists(installed), True)
            if os.path.exists(installed):
                with open(installed, "rb") as f:
                    check("retry recovery content", f.read(), payload)
            check("retry recovery tmp_dir empty", os.listdir(tmp_dir), [])


def find_inline_secrets_in_run_blocks(workflow_text):
    """Return (line_num, line) for secret expressions inside YAML run: values."""
    secret_re = re.compile(
        r"\$\{\{(?:(?!\}\}).)*"
        r"(?:\bsecrets\b\s*(?:\.|\[|\))"
        r"|\bgithub\b\s*(?:\.\s*token\b|\[\s*['\"]token['\"]\s*\]))",
        re.IGNORECASE,
    )
    run_line_re = re.compile(r"^(\s*(?:-\s+)?)run:\s*(.*)$")
    hits = []
    lines = workflow_text.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        m = run_line_re.match(line)
        if not m:
            i += 1
            continue
        indent = len(m.group(1))
        rest = m.group(2).strip()
        if rest and secret_re.search(rest):
            hits.append((i + 1, line.strip()))
        i += 1
        while i < len(lines):
            body_line = lines[i]
            if body_line.strip() == "":
                i += 1
                continue
            body_indent = len(body_line) - len(body_line.lstrip(" "))
            if body_indent <= indent:
                break
            if secret_re.search(body_line):
                hits.append((i + 1, body_line.strip()))
            i += 1
    return hits


def test_inline_secret_scanner_self_checks():
    clean_yaml = (
        "jobs:\n"
        "  j:\n"
        "    steps:\n"
        "      - run: |\n"
        "          echo ok\n"
        "        env:\n"
        "          TOKEN: ${{ secrets.GITHUB_TOKEN }}\n"
        "      - name: with-step\n"
        "        uses: actions/checkout@v4\n"
        "        with:\n"
        "          token: ${{ secrets.RELEASE_TOKEN }}\n"
    )
    check("scanner ignores env and with secrets", find_inline_secrets_in_run_blocks(clean_yaml), [])

    bad_cases = [
        ("block scalar secret", "      - name: s\n        run: |\n          echo ${{ secrets.FOO }}\n"),
        ("dash run block secret", "      - run: |\n          echo ${{ secrets.FOO }}\n"),
        ("single line secret", "      - name: s\n        run: echo ${{ github.token }}\n"),
        ("bracket secret", "      - name: s\n        run: |\n          echo ${{ secrets['FOO'] }}\n"),
        ("compound expr secret", "      - name: s\n        run: |\n          echo ${{ env.A || secrets.FOO }}\n"),
        ("toJSON secrets", "      - name: s\n        run: |\n          echo ${{ toJSON(secrets) }}\n"),
        ("multiline plain scalar", "      - name: s\n        run:\n          echo ${{ secrets.FOO }}\n"),
        ("multiline quoted scalar", '      - name: s\n        run: "echo\n          ${{ secrets.FOO }}"\n'),
    ]
    for label, sample in bad_cases:
        check(f"scanner detects {label}", len(find_inline_secrets_in_run_blocks(sample)), 1)


def test_workflows_have_no_inline_secrets_and_no_latest_uploader():
    workflows = sorted(
        glob.glob(os.path.join(WORKFLOWS_DIR, "*.yml"))
        + glob.glob(os.path.join(WORKFLOWS_DIR, "*.yaml"))
    )
    check("workflows discovered", len(workflows) > 0, True)
    pinned_macos = set(parse_pinned_macos_digests().keys())
    macos_call_re = re.compile(r"install-cloudsmith-uploader\.bash\s+([A-Za-z0-9._-]+)")
    macos_calls_found = 0

    for wf_path in workflows:
        name = os.path.basename(wf_path)
        with open(wf_path, encoding="utf-8") as f:
            text = f.read()
        hits = find_inline_secrets_in_run_blocks(text)
        check(f"{name} no inline secrets in run blocks", hits, [])
        check(
            f"{name} no cloudsmith-uploader releases/latest",
            "cloudsmith-uploader/releases/latest" in text,
            False,
        )
        for triple in macos_call_re.findall(text):
            macos_calls_found += 1
            check(
                f"{name} install-cloudsmith-uploader triple {triple} pinned",
                triple in pinned_macos,
                True,
            )

    check("workflows invoke install-cloudsmith-uploader.bash", macos_calls_found >= 1, True)

    for wf_name in ("release.yml", "nightlies.yml"):
        with open(os.path.join(WORKFLOWS_DIR, wf_name), encoding="utf-8") as f:
            text = f.read()
        invocations = text.count(r".\.ci-scripts\windows-install-cloudsmith-uploader.ps1")
        check(f"{wf_name} invokes Windows uploader script twice", invocations, 2)


def test_dockerfiles_and_scripts_pin_version_and_digests():
    dockerfiles = sorted(glob.glob(os.path.join(DOCKERFILES_DIR, "*", "Dockerfile")))
    uploader_dockerfiles = []
    dockerfile_digest_sets = []
    expected_url_fragment = (
        "cloudsmith-uploader/releases/download/"
        "${CLOUDSMITH_UPLOADER_VERSION}/"
        "cloudsmith-uploader-${UPLOADER_ARCH}-unknown-linux.tar.gz"
    )
    for df_path in dockerfiles:
        with open(df_path, encoding="utf-8") as f:
            text = f.read()
        if "cloudsmith-uploader" not in text:
            continue
        uploader_dockerfiles.append(df_path)
        rel = os.path.relpath(df_path, REPO_ROOT)
        check(f"{rel} no releases/latest", "cloudsmith-uploader/releases/latest" in text, False)
        check(f"{rel} pins version {VERSION}", f'CLOUDSMITH_UPLOADER_VERSION="{VERSION}"' in text, True)
        check(f"{rel} URL has no v prefix", expected_url_fragment in text, True)
        check(f"{rel} uses curl retries and timeouts", "--retry-all-errors" in text and "--speed-time" in text, True)
        check(f"{rel} downloads before tar (no pipe to tar)", "| tar" not in text, True)
        check(f"{rel} verifies sha512sum", "sha512sum -c -" in text, True)
        check(f"{rel} falls back to uname -m", 'ARCH="${TARGETARCH:-$(uname -m)}"' in text, True)
        check(f"{rel} rejects unknown TARGETARCH", "Unsupported TARGETARCH" in text, True)
        digests = re.findall(r'UPLOADER_SHA512="([0-9a-fA-F]{128})"', text)
        check(f"{rel} pins 2 distinct 128-hex digests", len(set(digests)), 2)
        dockerfile_digest_sets.append((rel, tuple(digests)))

    check("builder Dockerfiles using cloudsmith-uploader found", len(uploader_dockerfiles) >= 1, True)
    if dockerfile_digest_sets:
        first_rel, first_digests = dockerfile_digest_sets[0]
        for rel, digests in dockerfile_digest_sets[1:]:
            check(f"{rel} digests match {first_rel}", digests, first_digests)

    u24_arm64 = os.path.join(DOCKERFILES_DIR, "arm64-unknown-linux-ubuntu24.04-builder", "Dockerfile")
    u24_x86 = os.path.join(DOCKERFILES_DIR, "x86-64-unknown-linux-ubuntu24.04-builder", "Dockerfile")
    with open(u24_arm64, "rb") as f1, open(u24_x86, "rb") as f2:
        check("ubuntu24.04 arm64 and x86-64 Dockerfiles identical", f1.read() == f2.read(), True)

    with open(WIN_INSTALL_SCRIPT, encoding="utf-8") as f:
        ps_text = f.read()
    check("windows script no releases/latest", "cloudsmith-uploader/releases/latest" in ps_text, False)
    check(f"windows script pins version {VERSION}", f'$version = "{VERSION}"' in ps_text, True)
    check(
        "windows script URL has no v prefix",
        "releases/download/${version}/${zipName}" in ps_text,
        True,
    )
    check("windows script pins x86-64 triple", "x86-64-pc-windows-msvc" in ps_text, True)
    check("windows script pins arm64 triple", "arm64-pc-windows-msvc" in ps_text, True)
    check("windows script uses SHA512", "-Algorithm SHA512" in ps_text, True)
    check("windows script uses -LiteralPath for Expand-Archive", "Expand-Archive -Force -LiteralPath" in ps_text, True)
    check("windows script verifies leaf binary", "-PathType Leaf" in ps_text, True)
    check("windows script updates GITHUB_PATH", "$env:GITHUB_PATH" in ps_text, True)
    win_digests = re.findall(r'Sha512\s*=\s*"([0-9a-fA-F]{128})"', ps_text)
    check("windows script pins 2 distinct 128-hex digests", len(set(win_digests)), 2)

    with open(INSTALL_SCRIPT, encoding="utf-8") as f:
        macos_text = f.read()
    check("macos script no releases/latest", "cloudsmith-uploader/releases/latest" in macos_text, False)
    check(f"macos script pins version {VERSION}", f'VERSION="{VERSION}"' in macos_text, True)
    check(
        "macos script URL has no v prefix",
        "cloudsmith-uploader/releases/download/${VERSION}" in macos_text,
        True,
    )
    macos_digests = parse_pinned_macos_digests()
    check("macos script pins 2 distinct 128-hex digests", len(set(macos_digests.values())), 2)

    for dirpath, dirnames, filenames in os.walk(HERE):
        dirnames[:] = [d for d in dirnames if d != "__pycache__"]
        for fname in sorted(filenames):
            if fname.endswith(("_test.py", ".pyc", ".pyo")):
                continue
            fpath = os.path.join(dirpath, fname)
            rel = os.path.relpath(fpath, REPO_ROOT)
            with open(fpath, encoding="utf-8", errors="ignore") as f:
                content = f.read()
            check(
                f"{rel} no cloudsmith-uploader releases/latest",
                "cloudsmith-uploader/releases/latest" in content,
                False,
            )


def main():
    test_invalid_arguments_and_paths_fail_before_network()
    test_real_checksum_mismatch_rejects_and_preserves_existing()
    test_extract_and_install_for_both_macos_triples()
    test_post_download_failures_clean_staged_and_preserve_existing()
    test_http_404_fails_before_checksum_and_retries_recover()
    test_inline_secret_scanner_self_checks()
    test_workflows_have_no_inline_secrets_and_no_latest_uploader()
    test_dockerfiles_and_scripts_pin_version_and_digests()

    if FAILURES:
        for failure in FAILURES:
            print(f"FAIL: {failure}", file=sys.stderr)
        print(f"install_cloudsmith_uploader_test: {len(FAILURES)} check(s) failed")
        sys.exit(1)

    print("install_cloudsmith_uploader_test: all checks passed")


if __name__ == "__main__":
    main()
