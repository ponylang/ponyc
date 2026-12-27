#!/usr/bin/env python3
"""Unit and git integration tests for check_program_tests.py."""
import contextlib
import io
import os
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_program_tests as cpt


def write_file(root: Path, rel: str, content: str) -> None:
    p = root / rel
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(content, encoding='utf-8')


def git(cwd: Path, *args: str) -> str:
    env = os.environ.copy()
    env['GIT_AUTHOR_NAME'] = 'Test'
    env['GIT_AUTHOR_EMAIL'] = 'test@example.com'
    env['GIT_COMMITTER_NAME'] = 'Test'
    env['GIT_COMMITTER_EMAIL'] = 'test@example.com'
    proc = subprocess.run(
        ['git'] + list(args),
        cwd=str(cwd),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        check=True,
    )
    return proc.stdout.decode('utf-8', errors='replace').strip()


def run_cli(argv) -> tuple:
    out = io.StringIO()
    err = io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        rc = cpt.main(argv)
    return rc, out.getvalue(), err.getvalue()


def test_scanner_edge_cases() -> None:
    # Nested block comments and line comments preserve newlines.
    src = 'a /* outer /* inner */ still comment\n*/ b // line\nc'
    stripped = cpt.scan_pony_source(src, strip_strings=True)
    assert 'outer' not in stripped and 'inner' not in stripped
    assert 'still comment' not in stripped
    assert 'line' not in stripped
    assert stripped.count('\n') == 2
    assert 'a' in stripped and 'b' in stripped and 'c' in stripped

    # Char literal containing quote or escaped quote must not corrupt scanning.
    char_src = (
        'let q: U8 = \'"\'\n'
        'let sq: U8 = \'\\\'\'\n'
        'let s = "ok"\n'
        'let x\' = 1\n'
        'ifdef linux then None end\n'
    )
    s_true = cpt.scan_pony_source(char_src, strip_strings=True)
    assert 'ifdef' in s_true
    assert 'ok' not in s_true

    # Backslash escapes inside double-quoted strings (escaped quote & escaped backslash).
    esc_src = 'let a = "x \\"ifdef\\" y"\nlet b = "x \\\\" ifdef linux\n'
    s_esc = cpt.scan_pony_source(esc_src, strip_strings=True)
    assert s_esc.splitlines()[0].find('ifdef') == -1
    assert 'ifdef linux' in s_esc.splitlines()[1]

    # Multiline triple-quoted and double-quoted strings preserve line count.
    ml_src = 'let a = """line1\nline2\n"""\nlet b = "l3\nl4"\nactor Main\n'
    s_ml = cpt.scan_pony_source(ml_src, strip_strings=True)
    assert s_ml.count('\n') == ml_src.count('\n')
    assert 'line1' not in s_ml and 'l3' not in s_ml
    assert s_ml.splitlines()[-1] == 'actor Main'

    # 4+ trailing quotes on triple-quoted string must not leave a dangling quote.
    raw4 = 'let d = """hello""""\nifdef windows then None end\n'
    s_raw4 = cpt.scan_pony_source(raw4, strip_strings=True)
    assert 'hello' not in s_raw4
    assert 'ifdef' in s_raw4

    # Comment-only mode keeps string contents intact (needed for Check 3 and use "lib:).
    keep = 'use "lib:foo" // comment\nlet s = "/* not comment */ // also not"\n'
    s_false = cpt.scan_pony_source(keep, strip_strings=False)
    assert '"lib:foo"' in s_false
    assert '/* not comment */ // also not' in s_false
    assert 'comment\n' not in s_false


def test_parse_diff_z() -> None:
    payload = (
        b'A\0test/frontend-programs/a b/main.pony\0'
        b'M\0test/full-program-tests/c/main.pony\0'
        b'D\0test/inherit-programs/d/main.pony\0'
        b'R100\0test/full-program-tests/old/main.pony\0test/frontend-programs/new/main.pony\0'
        b'C095\0test/full-program-tests/x/main.pony\0test/full-program-tests/y/main.pony\0'
    )
    recs = cpt.parse_diff_z(payload)
    assert recs == [
        ('A', 'test/frontend-programs/a b/main.pony', None),
        ('M', 'test/full-program-tests/c/main.pony', None),
        ('D', 'test/inherit-programs/d/main.pony', None),
        ('R100', 'test/frontend-programs/new/main.pony', 'test/full-program-tests/old/main.pony'),
        ('C095', 'test/full-program-tests/y/main.pony', 'test/full-program-tests/x/main.pony'),
    ], recs

    for bad in (b'A\0', b'A', b'R100\0old\0', b'R100\0\0new\0', b'C100\0only\0'):
        raised = False
        try:
            cpt.parse_diff_z(bad)
        except cpt.CheckError:
            raised = True
        assert raised, 'Expected CheckError for {!r}'.format(bad)


def test_check1_new_dir_cap_and_renames() -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        suites = [
            'test/frontend-programs/new-0',
            'test/inherit-programs/new-1',
            'test/full-program-tests/new-2',
            'test/frontend-programs/new-3',
        ]
        for d in suites:
            write_file(root, d + '/main.pony', 'actor Main\n  new create(env: Env) => env.out.print("ok")\n')
            write_file(root, d + '/expected-stdout.txt', 'ok\n')
        diffs = [('A', d + '/main.pony', None) for d in suites]

        # 4 new dirs across all 3 suites fails default limit of 3.
        v = cpt.check_changes(root, set(), diffs, allow_many=False)
        assert len(v) == 1 and '[new-dir-cap]' in v[0], v

        # allow_many=True skips cap.
        assert cpt.check_changes(root, set(), diffs, allow_many=True) == []

        # Adding files to existing dirs, deleting files, and editing suite README do not count as new.
        existing = {suites[0], suites[1]}
        extra_diffs = diffs + [
            ('D', 'test/inherit-programs/removed/main.pony', None),
            ('M', 'test/full-program-tests/README.md', None),
        ]
        assert cpt.check_changes(root, existing, extra_diffs, allow_many=False) == []

        # Non-test c-src-only dir (no direct child *.pony) does not count.
        write_file(root, 'test/full-program-tests/helper-lib/c-src/foo.c', 'int f() { return 1; }\n')
        diffs_with_lib = diffs[:3] + [('A', 'test/full-program-tests/helper-lib/c-src/foo.c', None)]
        assert cpt.check_changes(root, set(), diffs_with_lib, allow_many=False) == []

        # Cross-suite rename of a direct .pony file whose old dir is gone does NOT count as new.
        rename_diffs = diffs[:3] + [
            ('R100', 'test/frontend-programs/new-3/main.pony', 'test/full-program-tests/old-3/main.pony')
        ]
        assert cpt.check_changes(root, set(), rename_diffs, allow_many=False) == []

        # Split-directory rename (old dir still holds another .pony file) MUST count as new.
        write_file(root, 'test/full-program-tests/old-split/other.pony', 'actor Main\n  new create(e: Env) => e.out.print("x")\n')
        split_rename_diffs = diffs[:3] + [
            ('R100', 'test/frontend-programs/new-3/main.pony', 'test/full-program-tests/old-split/main.pony')
        ]
        v_split = cpt.check_changes(root, set(), split_rename_diffs, allow_many=False)
        assert len(v_split) == 1 and '[new-dir-cap]' in v_split[0], v_split

        # Rename of only a .txt file (e.g., recycled expected-exit-code.txt) MUST still count as new.
        txt_rename_diffs = diffs[:3] + [
            ('A', 'test/frontend-programs/new-3/main.pony', None),
            ('R100', 'test/frontend-programs/new-3/expected-stdout.txt', 'test/full-program-tests/old-3/expected-stdout.txt'),
        ]
        v_txt = cpt.check_changes(root, set(), txt_rename_diffs, allow_many=False)
        assert len(v_txt) == 1 and '[new-dir-cap]' in v_txt[0], v_txt

        # Rename from outside the 3 suites (e.g., examples/) MUST still count as new.
        ext_rename_diffs = diffs[:3] + [
            ('R100', 'test/frontend-programs/new-3/main.pony', 'examples/demo/main.pony')
        ]
        v_ext = cpt.check_changes(root, set(), ext_rename_diffs, allow_many=False)
        assert len(v_ext) == 1 and '[new-dir-cap]' in v_ext[0], v_ext


def test_check2_full_program_compile_errors() -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)

        # Target-independent compile-error in full-program-tests -> FAIL (even if "ifdef" is in a comment/string).
        write_file(
            root,
            'test/full-program-tests/bad-ce/main.pony',
            '// ifdef windows\nactor Main\n  new create(env: Env) =>\n    let s = "Platform"\n',
        )
        write_file(root, 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'main.pony:1:1: err\n')

        v = cpt.check_changes(
            root,
            set(),
            [
                ('A', 'test/full-program-tests/bad-ce/main.pony', None),
                ('A', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', None),
            ],
        )
        assert len(v) == 1 and '[full-program-compile-error]' in v[0], v

        # Modifying an existing expected-compile-errors.txt -> PASS.
        assert cpt.check_changes(
            root,
            {'test/full-program-tests/bad-ce'},
            [('M', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', None)],
        ) == []

        # In-suite whole-directory rename -> PASS.
        assert cpt.check_changes(
            root,
            {'test/full-program-tests/old-ce'},
            [
                ('R100', 'test/full-program-tests/bad-ce/main.pony', 'test/full-program-tests/old-ce/main.pony'),
                ('R100', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'test/full-program-tests/old-ce/expected-compile-errors.txt'),
            ],
        ) == []

        # Recycled expected-compile-errors.txt rename from an unrelated deleted dir -> FAIL.
        v_recycled = cpt.check_changes(
            root,
            {'test/full-program-tests/deleted-ce'},
            [
                ('A', 'test/full-program-tests/bad-ce/main.pony', None),
                ('R080', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'test/full-program-tests/deleted-ce/expected-compile-errors.txt'),
            ],
        )
        assert len(v_recycled) == 1 and '[full-program-compile-error]' in v_recycled[0], v_recycled

        # Copy (C100) from existing full-program-tests dir -> FAIL.
        v_copy = cpt.check_changes(
            root,
            {'test/full-program-tests/existing-ce'},
            [
                ('A', 'test/full-program-tests/bad-ce/main.pony', None),
                ('C100', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'test/full-program-tests/existing-ce/expected-compile-errors.txt'),
            ],
        )
        assert len(v_copy) == 1 and '[full-program-compile-error]' in v_copy[0], v_copy

        # Renaming expected-stdout.txt -> expected-compile-errors.txt in place -> FAIL.
        v_kind = cpt.check_changes(
            root,
            {'test/full-program-tests/bad-ce'},
            [
                ('R100', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'test/full-program-tests/bad-ce/expected-stdout.txt'),
            ],
        )
        assert len(v_kind) == 1 and '[full-program-compile-error]' in v_kind[0], v_kind

        # Moving from frontend-programs into full-program-tests -> FAIL.
        v_move = cpt.check_changes(
            root,
            set(),
            [
                ('R100', 'test/full-program-tests/bad-ce/expected-compile-errors.txt', 'test/frontend-programs/bad-ce/expected-compile-errors.txt'),
            ],
        )
        assert len(v_move) == 1 and '[full-program-compile-error]' in v_move[0], v_move

        # Target-independent compile errors in frontend-programs and inherit-programs -> PASS.
        for suite in ('test/frontend-programs', 'test/inherit-programs'):
            d = suite + '/ok-suite-ce'
            write_file(root, d + '/main.pony', 'actor Main\n  new create(env: Env) => None\n')
            write_file(root, d + '/expected-compile-errors.txt', 'main.pony:1:1: err\n')
            assert cpt.check_changes(
                root,
                set(),
                [('A', d + '/main.pony', None), ('A', d + '/expected-compile-errors.txt', None)],
            ) == []

        # Target-dependent cases -> PASS (ifdef, Platform, single-line & multi-line conditional use, lib:, c-src/ non-C file, .c file).
        ok_cases = [
            ('ok-ifdef', 'actor Main\n  new create(env: Env) =>\n    ifdef linux then None end\n', None),
            ('ok-platform', 'actor Main\n  new create(env: Env) =>\n    Platform.windows()\n', None),
            ('ok-use-if', 'use "files" if linux\nactor Main\n  new create(env: Env) => None\n', None),
            ('ok-use-if-ml', 'use @snprintf[I32](p: Pointer[U8])\n  if not windows\nactor Main\n  new create(env: Env) => None\n', None),
            ('ok-use-lib', 'use "lib:foo"\nactor Main\n  new create(env: Env) => None\n', None),
            ('ok-csrc-dir', 'actor Main\n  new create(env: Env) => None\n', ('c-src/helper.S', '.text\n')),
            ('ok-cfile', 'actor Main\n  new create(env: Env) => None\n', ('helper.c', 'int x = 1;\n')),
        ]
        for name, pony, extra in ok_cases:
            d = 'test/full-program-tests/' + name
            write_file(root, d + '/main.pony', pony)
            write_file(root, d + '/expected-compile-errors.txt', 'main.pony:1:1: err\n')
            if extra is not None:
                write_file(root, d + '/' + extra[0], extra[1])
            res = cpt.check_changes(
                root,
                set(),
                [('A', d + '/main.pony', None), ('A', d + '/expected-compile-errors.txt', None)],
            )
            assert res == [], (name, res)


def test_check3_duplicate_program_args() -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)
        for name, comment, ws, args in [
            ('opt-a', '// comment A\n', '  ', '--ponymaxthreads=1\n'),
            ('opt-b', '/* comment B */\n', '    ', '--ponymaxthreads=2\n'),
        ]:
            d = 'test/full-program-tests/' + name
            write_file(
                root,
                d + '/main.pony',
                comment + 'actor Main\n' + ws + 'new create(env: Env) => env.out.print("hi")\n',
            )
            write_file(root, d + '/program-args.txt', args)

        diffs = [
            ('A', 'test/full-program-tests/opt-a/main.pony', None),
            ('A', 'test/full-program-tests/opt-b/main.pony', None),
        ]
        v = cpt.check_changes(root, set(), diffs)
        assert len(v) == 1 and '[duplicate-program-args]' in v[0], v

        # Existing dir + one new dir with same source -> PASS (only 1 new dir).
        assert cpt.check_changes(root, {'test/full-program-tests/opt-a'}, diffs) == []

        # Identical main.pony but differing in subpackage .pony -> PASS.
        write_file(root, 'test/full-program-tests/opt-b/sub/sub.pony', 'primitive Sub\n')
        assert cpt.check_changes(root, set(), diffs) == []

        # Identical main.pony but differing in C shim -> PASS.
        (root / 'test/full-program-tests/opt-b/sub/sub.pony').unlink()
        write_file(root, 'test/full-program-tests/opt-b/shim.c', 'int g() { return 2; }\n')
        assert cpt.check_changes(root, set(), diffs) == []


def test_check4_empty_main() -> None:
    with tempfile.TemporaryDirectory() as td:
        root = Path(td)

        # Bare compile-only empty Main (with docstring and comments) in frontend-programs and inherit-programs -> FAIL.
        for suite in ('test/frontend-programs', 'test/inherit-programs'):
            d = suite + '/empty-compile-only'
            write_file(
                root,
                d + '/main.pony',
                'primitive Helper\n  fun f(): U32 => 1\n\n'
                'actor Main\n  """Doc."""\n  // comment\n  new create(env: Env) =>\n    None\n',
            )
            v = cpt.check_changes(root, set(), [('A', d + '/main.pony', None)])
            assert len(v) == 1 and '[empty-main]' in v[0], (suite, v)

        # Valid runnable / exempt cases -> PASS.
        ok_programs = [
            ('with-print', 'actor Main\n  new create(env: Env) => env.out.print("ok")\n', None),
            ('with-init', 'primitive P\n  fun _init() => None\nactor Main\n  new create(env: Env) => None\n', None),
            ('with-init-ml', 'primitive P\n  fun\n    _init() => None\nactor Main\n  new create(env: Env) => None\n', None),
            ('with-final', 'primitive P\n  fun _final() => None\nactor Main\n  new create(env: Env) => None\n', None),
            ('with-sub-init', 'use "sub"\nactor Main\n  new create(env: Env) => None\n', ('sub/s.pony', 'primitive S\n  fun _final() => None\n')),
            ('with-use-ffi', 'use @foo[None]()\nactor Main\n  new create(env: Env) => None\n', None),
            ('with-trait', 'trait T\nactor Main is T\n  new create(env: Env) => None\n', None),
            ('with-default-arg', 'class R\nactor Main\n  new create(env: Env, r: R = R) => None\n', None),
            ('with-override', 'actor Main\n  new create(env: Env) => None\n  fun @runtime_override_defaults(rto: RuntimeOptions) => None\n', None),
            ('with-csrc', 'actor Main\n  new create(env: Env) => None\n', ('c-src/helper.S', '.text\n')),
            ('with-cfile', 'actor Main\n  new create(env: Env) => None\n', ('helper.c', 'int x;\n')),
        ]
        for exempt_name in sorted(cpt.CHECK4_EXEMPT_FILES):
            ok_programs.append((
                'exempt-' + exempt_name.replace('.', '-'),
                'actor Main\n  new create(env: Env) => None\n',
                (exempt_name, 'x\n'),
            ))

        for name, pony, extra in ok_programs:
            d = 'test/frontend-programs/' + name
            write_file(root, d + '/main.pony', pony)
            if extra is not None:
                write_file(root, d + '/' + extra[0], extra[1])
            res = cpt.check_changes(root, set(), [('A', d + '/main.pony', None)])
            assert res == [], (name, res)


def test_git_integration_and_cli() -> None:
    with tempfile.TemporaryDirectory() as td:
        repo = Path(td)
        git(repo, 'init', '-b', 'main')
        write_file(repo, 'test/frontend-programs/existing-1/main.pony', 'actor Main\n  new create(env: Env) => env.out.print("1")\n')
        # A legacy empty-Main dir that main will later delete: if merge-base is broken,
        # diffing against main HEAD would falsely blame the feature branch for adding it.
        write_file(repo, 'test/frontend-programs/main-deleted-empty/main.pony', 'actor Main\n  new create(env: Env) => None\n')
        write_file(repo, 'test/full-program-tests/to-move/main.pony', 'actor Main\n  new create(env: Env) => env.out.print("m")\n')
        git(repo, 'add', '.')
        git(repo, 'commit', '-m', 'base')

        # Branch off feature before main deletes main-deleted-empty.
        git(repo, 'checkout', '-b', 'feature')
        write_file(repo, 'test/frontend-programs/existing-1/main.pony', 'actor Main\n  new create(env: Env) => env.out.print("1b")\n')
        # Add 3 valid new dirs (at cap): miscounting existing-1 or main-deleted-empty trips Check 1.
        for i in range(3):
            write_file(
                repo,
                'test/frontend-programs/new-{}/main.pony'.format(i),
                'actor Main\n  new create(env: Env) => env.out.print("{}")\n'.format(i),
            )
        # End-to-end git mv across suites must not count toward cap.
        (repo / 'test/inherit-programs/moved').mkdir(parents=True, exist_ok=True)
        git(repo, 'mv', 'test/full-program-tests/to-move/main.pony', 'test/inherit-programs/moved/main.pony')
        git(repo, 'add', '.')
        git(repo, 'commit', '-m', 'feature work')

        # Advance main by deleting main-deleted-empty.
        git(repo, 'checkout', 'main')
        git(repo, 'rm', '-rf', 'test/frontend-programs/main-deleted-empty')
        git(repo, 'commit', '-m', 'delete empty on main')

        # Check feature against main: merge-base excludes main's deletion -> PASS.
        git(repo, 'checkout', 'feature')
        assert cpt.run_repo_check(repo, 'main') == []

        # CLI exit 0 on clean branch.
        rc0, out0, err0 = run_cli(['--repo-root', str(repo), '--base', 'main'])
        assert rc0 == 0 and 'check_program_tests: ok' in out0 and err0 == '', (rc0, out0, err0)

        # CLI exit 1 when --max-new-dirs is lowered below 3, and exit 0 with --allow-many.
        rc1, out1, err1 = run_cli(['--repo-root', str(repo), '--base', 'main', '--max-new-dirs', '2'])
        assert rc1 == 1 and out1 == '' and '[new-dir-cap]' in err1, (rc1, out1, err1)
        rc_allow, out_allow, err_allow = run_cli(['--repo-root', str(repo), '--base', 'main', '--max-new-dirs', '2', '--allow-many'])
        assert rc_allow == 0 and 'check_program_tests: ok' in out_allow and err_allow == '', (rc_allow, out_allow, err_allow)

        # Simulate GitHub pull_request synthetic merge commit (HEAD^1 = main, HEAD^2 = feature).
        git(repo, 'checkout', '-b', 'pr-merge', 'main')
        git(repo, 'merge', '--no-ff', 'feature', '-m', 'Merge feature into main')
        assert cpt.run_repo_check(repo, 'HEAD^1') == []

        # Adding a 4th dir on pr-merge triggers Check 1 via run_repo_check.
        write_file(repo, 'test/frontend-programs/new-3/main.pony', 'actor Main\n  new create(env: Env) => env.out.print("3")\n')
        git(repo, 'add', '.')
        git(repo, 'commit', '-m', 'add 4th dir')
        v4 = cpt.run_repo_check(repo, 'main')
        assert len(v4) == 1 and '[new-dir-cap]' in v4[0], v4

        # Invalid --base fails closed with exit 2 (captured cleanly, no stderr leak).
        rc2, out2, err2 = run_cli(['--repo-root', str(repo), '--base', 'does-not-exist'])
        assert rc2 == 2 and out2 == '' and 'error:' in err2, (rc2, out2, err2)

        # Disjoint / orphan branch with no common ancestor fails closed with CheckError.
        git(repo, 'checkout', '--orphan', 'orphan-base')
        git(repo, 'rm', '-rf', '.')
        write_file(repo, 'README.md', 'orphan\n')
        git(repo, 'add', 'README.md')
        git(repo, 'commit', '-m', 'orphan')
        git(repo, 'checkout', 'feature')
        rc_orphan, _, err_orphan = run_cli(['--repo-root', str(repo), '--base', 'orphan-base'])
        assert rc_orphan == 2 and 'error:' in err_orphan, (rc_orphan, err_orphan)


def main() -> int:
    tests = [
        test_scanner_edge_cases,
        test_parse_diff_z,
        test_check1_new_dir_cap_and_renames,
        test_check2_full_program_compile_errors,
        test_check3_duplicate_program_args,
        test_check4_empty_main,
        test_git_integration_and_cli,
    ]
    for fn in tests:
        fn()
    print('check_program_tests_test: {} tests passed'.format(len(tests)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
