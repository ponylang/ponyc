#!/usr/bin/env python3
"""Self-contained tests for download-verified.bash and VM provisioning scripts.

Download cases run download-verified.bash against a local HTTP server with no
external network access.

Run: python3 .ci-scripts/download_verified_test.py
Exits 0 if every check passes, 1 otherwise.
"""
import hashlib
import http.server
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.dirname(HERE)
SCRIPT = os.path.join(HERE, "download-verified.bash")
FREEBSD_PROVISION = os.path.join(HERE, "bsd", "freebsd-provision.bash")

PROVISION_SCRIPTS = (
    os.path.join(HERE, "bsd", "dragonfly-provision.bash"),
    os.path.join(HERE, "bsd", "freebsd-provision.bash"),
    os.path.join(HERE, "bsd", "openbsd-provision.bash"),
    os.path.join(HERE, "linux32", "i386-provision.bash"),
)
I386_ENV = os.path.join(HERE, "linux32", "i386-alpine.env")
FREEBSD_WORKFLOWS = (
    os.path.join(REPO_ROOT, ".github", "workflows", "ponyc-tier3.yml"),
    os.path.join(REPO_ROOT, ".github", "workflows", "update-lib-cache.yml"),
)

PAYLOAD = b"verified-image-payload\n"
PAYLOAD_SHA256 = hashlib.sha256(PAYLOAD).hexdigest()
WRONG_SHA256 = "0" * 64
ERROR_404_BODY = b"not found error body\n"
ERROR_404_SHA256 = hashlib.sha256(ERROR_404_BODY).hexdigest()
HEX64_RE = re.compile(r"^[0-9a-fA-F]{64}$")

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


class StubServer:
    """Local HTTP server recording requests and serving controlled responses."""

    def __init__(self):
        self.lock = threading.Lock()
        self.counts = {}
        self.total_requests = 0
        self.stop_event = threading.Event()
        outer = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                return

            def do_GET(self):
                with outer.lock:
                    outer.total_requests += 1
                    n = outer.counts.get(self.path, 0) + 1
                    outer.counts[self.path] = n

                if self.path == "/ok":
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(PAYLOAD)))
                    self.end_headers()
                    self.wfile.write(PAYLOAD)
                elif self.path == "/redirect":
                    self.send_response(302)
                    self.send_header("Location", "/ok")
                    self.end_headers()
                elif self.path == "/flaky":
                    if n <= 2:
                        body = b"temporary server error\n"
                        self.send_response(500)
                        self.send_header("Content-Length", str(len(body)))
                        self.end_headers()
                        self.wfile.write(body)
                    else:
                        self.send_response(200)
                        self.send_header("Content-Length", str(len(PAYLOAD)))
                        self.end_headers()
                        self.wfile.write(PAYLOAD)
                elif self.path == "/flaky404":
                    if n == 1:
                        body = b"transient mirror miss\n"
                        self.send_response(404)
                        self.send_header("Content-Length", str(len(body)))
                        self.end_headers()
                        self.wfile.write(body)
                    else:
                        self.send_response(200)
                        self.send_header("Content-Length", str(len(PAYLOAD)))
                        self.end_headers()
                        self.wfile.write(PAYLOAD)
                elif self.path == "/stalled":
                    if n == 1:
                        self.send_response(200)
                        self.send_header("Content-Length", str(len(PAYLOAD)))
                        self.end_headers()
                        try:
                            self.wfile.write(PAYLOAD[:4])
                            self.wfile.flush()
                            outer.stop_event.wait(timeout=5)
                        except OSError:
                            pass
                    else:
                        self.send_response(200)
                        self.send_header("Content-Length", str(len(PAYLOAD)))
                        self.end_headers()
                        self.wfile.write(PAYLOAD)
                elif self.path == "/always500":
                    body = b"persistent server error\n"
                    self.send_response(500)
                    self.send_header("Content-Length", str(len(body)))
                    self.end_headers()
                    self.wfile.write(body)
                elif self.path == "/notfound":
                    self.send_response(404)
                    self.send_header("Content-Length", str(len(ERROR_404_BODY)))
                    self.end_headers()
                    self.wfile.write(ERROR_404_BODY)
                else:
                    self.send_response(404)
                    self.end_headers()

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
        self.stop_event.set()
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)

    def url(self, path):
        return f"http://127.0.0.1:{self.port}{path}"

    def count(self, path):
        with self.lock:
            return self.counts.get(path, 0)

    def total_count(self):
        with self.lock:
            return self.total_requests


def run_helper(args, retry=0, retry_delay=1, extra_env=None, timeout=15):
    env = dict(os.environ)
    for var in PROXY_VARS + CURL_OVERRIDE_VARS:
        env.pop(var, None)
    env["NO_PROXY"] = "127.0.0.1"
    if retry is not None:
        env["CURL_RETRY"] = str(retry)
    if retry_delay is not None:
        env["CURL_RETRY_DELAY"] = str(retry_delay)
    if extra_env:
        env.update(extra_env)
    return subprocess.run(
        ["bash", SCRIPT, *args],
        env=env,
        capture_output=True,
        text=True,
        timeout=timeout,
    )


def test_valid_download_lowercase_and_uppercase_sha256():
    with StubServer() as srv:
        for label, digest in (
            ("lowercase", PAYLOAD_SHA256.lower()),
            ("uppercase", PAYLOAD_SHA256.upper()),
        ):
            with tempfile.TemporaryDirectory() as tmp:
                dest = os.path.join(tmp, "image.bin")
                proc = run_helper([srv.url("/ok"), dest, digest])
                check(f"{label} exit", proc.returncode, 0)
                check(f"{label} dest exists", os.path.exists(dest), True)
                if os.path.exists(dest):
                    with open(dest, "rb") as f:
                        check(f"{label} content", f.read(), PAYLOAD)
                check(f"{label} dir entries", os.listdir(tmp), ["image.bin"])


def test_valid_download_overwrites_existing_dest():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "image.bin")
            with open(dest, "wb") as f:
                f.write(b"stale-contents\n")
            proc = run_helper([srv.url("/ok"), dest, PAYLOAD_SHA256])
            check("overwrite exit", proc.returncode, 0)
            check("overwrite dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("overwrite content", f.read(), PAYLOAD)
            check("overwrite dir entries", os.listdir(tmp), ["image.bin"])


def test_default_env_unset_and_empty():
    with StubServer() as srv:
        for label, retry, retry_delay, extra_env in (
            ("unset defaults", None, None, None),
            (
                "empty defaults",
                "",
                "",
                {
                    "CURL_CONNECT_TIMEOUT": "",
                    "CURL_SPEED_LIMIT": "",
                    "CURL_SPEED_TIME": "",
                },
            ),
        ):
            with tempfile.TemporaryDirectory() as tmp:
                dest = os.path.join(tmp, "image.bin")
                proc = run_helper(
                    [srv.url("/ok"), dest, PAYLOAD_SHA256],
                    retry=retry,
                    retry_delay=retry_delay,
                    extra_env=extra_env,
                )
                check(f"{label} exit", proc.returncode, 0)
                check(f"{label} dest exists", os.path.exists(dest), True)
                if os.path.exists(dest):
                    with open(dest, "rb") as f:
                        check(f"{label} content", f.read(), PAYLOAD)
                check(f"{label} dir entries", os.listdir(tmp), ["image.bin"])


def test_checksum_mismatch_leaves_no_output_and_preserves_existing():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "image.bin")
            proc = run_helper([srv.url("/ok"), dest, WRONG_SHA256])
            check("mismatch exit nonzero", proc.returncode != 0, True)
            check("mismatch dest absent", os.path.exists(dest), False)
            check("mismatch no temp files", os.listdir(tmp), [])

        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "existing.bin")
            original = b"original-contents\n"
            with open(dest, "wb") as f:
                f.write(original)
            proc = run_helper([srv.url("/ok"), dest, WRONG_SHA256])
            check("mismatch existing exit nonzero", proc.returncode != 0, True)
            check("mismatch existing dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("mismatch existing preserved", f.read(), original)
            check(
                "mismatch existing dir entries",
                os.listdir(tmp),
                ["existing.bin"],
            )


def test_retry_recovery_on_transient_500():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "flaky.bin")
            proc = run_helper(
                [srv.url("/flaky"), dest, PAYLOAD_SHA256],
                retry=2,
                retry_delay=1,
            )
            check("flaky exit", proc.returncode, 0)
            check("flaky request count", srv.count("/flaky"), 3)
            check("flaky dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("flaky content", f.read(), PAYLOAD)
            check("flaky dir entries", os.listdir(tmp), ["flaky.bin"])


def test_retry_all_errors_recovers_from_transient_404():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "flaky404.bin")
            proc = run_helper(
                [srv.url("/flaky404"), dest, PAYLOAD_SHA256],
                retry=1,
                retry_delay=1,
            )
            check("flaky404 exit", proc.returncode, 0)
            check("flaky404 request count", srv.count("/flaky404"), 2)
            check("flaky404 dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("flaky404 content", f.read(), PAYLOAD)
            check("flaky404 dir entries", os.listdir(tmp), ["flaky404.bin"])


def test_stalled_transfer_aborts_and_recovers_on_retry():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "stalled.bin")
            start = time.monotonic()
            proc = run_helper(
                [srv.url("/stalled"), dest, PAYLOAD_SHA256],
                retry=1,
                retry_delay=1,
                extra_env={"CURL_SPEED_LIMIT": "100", "CURL_SPEED_TIME": "1"},
                timeout=10,
            )
            elapsed = time.monotonic() - start
            check("stalled exit", proc.returncode, 0)
            check("stalled request count", srv.count("/stalled"), 2)
            check("stalled recovered before server wait", elapsed < 5.0, True)
            check("stalled dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("stalled content", f.read(), PAYLOAD)
            check("stalled dir entries", os.listdir(tmp), ["stalled.bin"])


def test_retry_exhaustion_on_persistent_500():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "always500.bin")
            proc = run_helper(
                [srv.url("/always500"), dest, PAYLOAD_SHA256],
                retry=1,
                retry_delay=1,
            )
            check("always500 exit nonzero", proc.returncode != 0, True)
            check("always500 request count", srv.count("/always500"), 2)
            check("always500 dest absent", os.path.exists(dest), False)
            check("always500 no temp files", os.listdir(tmp), [])


def test_http_404_fails_even_when_error_body_hash_matches():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "missing.bin")
            proc = run_helper(
                [srv.url("/notfound"), dest, ERROR_404_SHA256],
                retry=0,
                retry_delay=1,
            )
            check("404 exit nonzero", proc.returncode != 0, True)
            check("404 dest absent", os.path.exists(dest), False)
            check("404 no temp files", os.listdir(tmp), [])

        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "existing.bin")
            original = b"keep-me\n"
            with open(dest, "wb") as f:
                f.write(original)
            proc = run_helper(
                [srv.url("/notfound"), dest, ERROR_404_SHA256],
                retry=0,
                retry_delay=1,
            )
            check("404 existing exit nonzero", proc.returncode != 0, True)
            check("404 existing dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("404 existing preserved", f.read(), original)
            check("404 existing dir entries", os.listdir(tmp), ["existing.bin"])


def test_redirect_followed():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "redirected.bin")
            proc = run_helper([srv.url("/redirect"), dest, PAYLOAD_SHA256])
            check("redirect exit", proc.returncode, 0)
            check("redirect dest exists", os.path.exists(dest), True)
            if os.path.exists(dest):
                with open(dest, "rb") as f:
                    check("redirect content", f.read(), PAYLOAD)
            check("redirect dir entries", os.listdir(tmp), ["redirected.bin"])


def test_invalid_arguments_fail_before_network():
    with StubServer() as srv:
        with tempfile.TemporaryDirectory() as tmp:
            dest = os.path.join(tmp, "out.bin")
            existing_dir = os.path.join(tmp, "subdir")
            os.mkdir(existing_dir)
            cases = [
                ("too few args", [srv.url("/ok"), dest], "Usage:"),
                ("too many args", [srv.url("/ok"), dest, PAYLOAD_SHA256, "x"], "Usage:"),
                ("empty url", ["", dest, PAYLOAD_SHA256], "non-empty"),
                ("empty dest", [srv.url("/ok"), "", PAYLOAD_SHA256], "non-empty"),
                ("existing dir dest", [srv.url("/ok"), existing_dir, PAYLOAD_SHA256], "not a directory"),
                ("trailing slash dest", [srv.url("/ok"), existing_dir + "/", PAYLOAD_SHA256], "not a directory"),
                ("empty sha256", [srv.url("/ok"), dest, ""], "Invalid SHA-256"),
                ("short sha256 (63)", [srv.url("/ok"), dest, "a" * 63], "Invalid SHA-256"),
                ("long sha256 (65)", [srv.url("/ok"), dest, "a" * 65], "Invalid SHA-256"),
                ("non-hex sha256", [srv.url("/ok"), dest, "g" * 64], "Invalid SHA-256"),
                ("utf8 non-ascii sha256", [srv.url("/ok"), dest, "\u00e9" + "a" * 63], "Invalid SHA-256"),
            ]
            for label, args, err_substr in cases:
                proc = run_helper(args)
                check(f"{label} exit nonzero", proc.returncode != 0, True)
                check(
                    f"{label} stderr mentions {err_substr!r}",
                    err_substr in proc.stderr,
                    True,
                )
            check("invalid args no files in tmp", os.listdir(tmp), ["subdir"])
            check("invalid args subdir still empty", os.listdir(existing_dir), [])
        check("invalid args zero requests", srv.total_count(), 0)


def test_freebsd_unknown_version_fails_fast():
    with tempfile.TemporaryDirectory() as tmp:
        # Stub sudo so a regression in the version guard cannot invoke host sudo.
        sudo_stub = os.path.join(tmp, "sudo")
        with open(sudo_stub, "w", encoding="utf-8") as f:
            f.write("#!/bin/sh\nexit 99\n")
        os.chmod(sudo_stub, 0o755)

        env = dict(os.environ)
        env["PATH"] = tmp + os.pathsep + env.get("PATH", "")
        # Pop workspace/temp vars so the script must exit before VM_ARTIFACTS setup.
        env.pop("GITHUB_WORKSPACE", None)
        env.pop("RUNNER_TEMP", None)
        env["FREEBSD_VERSION"] = "99.9"
        proc = subprocess.run(
            ["bash", FREEBSD_PROVISION],
            env=env,
            capture_output=True,
            text=True,
            timeout=15,
        )
        check("freebsd unknown version exit nonzero", proc.returncode != 0, True)
        check(
            "freebsd unknown version mentions CHECKSUM.SHA256",
            "CHECKSUM.SHA256" in proc.stderr,
            True,
        )


def test_provisioning_scripts_wiring_and_workflow_parity():
    sha_assign_re = re.compile(r'^\s*([A-Z0-9_]+SHA256)="?([^"\s]+)"?\s*$')
    helper_call_re = re.compile(
        r'bash\s+"\$\(dirname "\$0"\)/\.\./download-verified\.bash"'
    )
    bare_curl_re = re.compile(r"(^|[^#\n]*\s)curl\s")

    for script_path in PROVISION_SCRIPTS:
        name = os.path.basename(script_path)
        with open(script_path, encoding="utf-8") as f:
            text = f.read()
        check(f"{name} invokes download-verified.bash", bool(helper_call_re.search(text)), True)
        helper_resolved = os.path.normpath(
            os.path.join(os.path.dirname(script_path), "..", "download-verified.bash")
        )
        check(f"{name} helper path resolves", helper_resolved, SCRIPT)
        non_comment_lines = [
            line for line in text.splitlines() if not line.lstrip().startswith("#")
        ]
        check(
            f"{name} has no bare curl calls",
            any(bare_curl_re.search(line) for line in non_comment_lines),
            False,
        )
        for line in non_comment_lines:
            match = sha_assign_re.match(line)
            if match:
                var, digest = match.groups()
                check(f"{name} {var} is 64-hex", bool(HEX64_RE.match(digest)), True)

    with open(I386_ENV, encoding="utf-8") as f:
        env_text = f.read()
    netboot_match = re.search(r"^NETBOOT_SHA256=(\S+)$", env_text, re.MULTILINE)
    check("i386-alpine.env defines NETBOOT_SHA256", netboot_match is not None, True)
    if netboot_match:
        check(
            "i386-alpine.env NETBOOT_SHA256 is 64-hex",
            bool(HEX64_RE.match(netboot_match.group(1))),
            True,
        )

    with open(FREEBSD_PROVISION, encoding="utf-8") as f:
        freebsd_text = f.read()
    pinned_freebsd = set(
        re.findall(
            r'^\s*([0-9]+\.[0-9]+)\)\s*\n(?:\s*#.*\n)*\s*FREEBSD_SHA256="([0-9a-fA-F]{64})"',
            freebsd_text,
            re.MULTILINE,
        )
    )
    pinned_versions = {ver for ver, _ in pinned_freebsd}
    check("freebsd-provision.bash has pinned versions", bool(pinned_versions), True)

    for wf_path in FREEBSD_WORKFLOWS:
        wf_name = os.path.basename(wf_path)
        with open(wf_path, encoding="utf-8") as f:
            wf_text = f.read()
        versions = re.findall(r"FREEBSD_VERSION:\s*['\"]?([0-9]+\.[0-9]+)['\"]?", wf_text)
        check(f"{wf_name} sets FREEBSD_VERSION", bool(versions), True)
        for ver in versions:
            check(
                f"{wf_name} FREEBSD_VERSION {ver} pinned in freebsd-provision.bash",
                ver in pinned_versions,
                True,
            )


def main():
    test_valid_download_lowercase_and_uppercase_sha256()
    test_valid_download_overwrites_existing_dest()
    test_default_env_unset_and_empty()
    test_checksum_mismatch_leaves_no_output_and_preserves_existing()
    test_retry_recovery_on_transient_500()
    test_retry_all_errors_recovers_from_transient_404()
    test_stalled_transfer_aborts_and_recovers_on_retry()
    test_retry_exhaustion_on_persistent_500()
    test_http_404_fails_even_when_error_body_hash_matches()
    test_redirect_followed()
    test_invalid_arguments_fail_before_network()
    test_freebsd_unknown_version_fails_fast()
    test_provisioning_scripts_wiring_and_workflow_parity()

    if FAILURES:
        for failure in FAILURES:
            print(f"FAIL: {failure}", file=sys.stderr)
        print(f"download_verified_test: {len(FAILURES)} check(s) failed")
        sys.exit(1)

    print("download_verified_test: all checks passed")


if __name__ == "__main__":
    main()
