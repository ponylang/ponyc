#!/usr/bin/env python3
"""Check new program-test directories in a PR against ponyc test placement rules.

Inspects changes under `test/full-program-tests/`, `test/frontend-programs/`, and
`test/inherit-programs/` against a base commit and reports:
  1. Adding more than `--max-new-dirs` (default 3) new test directories unless
     `--allow-many` is set.
  2. Adding or moving a target-independent `expected-compile-errors.txt` test
     into `test/full-program-tests/`.
  3. Adding two or more new `program-args.txt` test directories with identical
     normalized source code.
  4. Adding a runnable test directory whose `actor Main` only defines
     `new create(...) => None` and performs no runtime checks.

Stdlib only, Python 3.9+.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple

TEST_SUITES = (
    'test/full-program-tests',
    'test/frontend-programs',
    'test/inherit-programs',
)
FULL_PROGRAM_SUITE = 'test/full-program-tests'
C_SOURCE_EXTS = ('.c', '.cc', '.cpp', '.h', '.hpp')
CHECK4_EXEMPT_FILES = frozenset((
    'expected-compile-errors.txt',
    'expected-stdout.txt',
    'expected-exit-code.txt',
    'stdin.txt',
    'stdin-after-stdout.txt',
    'program-args.txt',
))
DEFAULT_MAX_NEW_DIRS = 3

USE_LIB_RE = re.compile(r'\buse\s+(?:[A-Za-z_]\w*\s*=\s*)?"lib:')
TARGET_DEP_RE = re.compile(r'\bifdef\b|\bPlatform\b')
USE_DECL_RE = re.compile(r'^use\b')
WORD_IF_RE = re.compile(r'\bif\b')
FFI_OR_INIT_RE = re.compile(
    r'\buse\s+@|@[A-Za-z_]\w*\s*(?:\[|\()|'
    r'\bfun\b(?:\s*\\[^\\]*\\)?(?:\s+(?:iso|trn|ref|val|box|tag))?\s+_(?:init|final)\s*\('
)
TOP_DECL_RE = re.compile(
    r'^(?:actor|class|primitive|struct|trait|interface|type|use)\b'
)
ACTOR_MAIN_RE = re.compile(
    r'^actor\b(?:\s*\\[^\\]*\\)?\s+Main\b(?P<tail>[^\n]*)'
)
EMPTY_CREATE_RE = re.compile(
    r'^(?:""\s*)*'
    r'new\b(?:\s*\\[^\\]*\\)?(?:\s+(?:iso|trn|ref|val|box|tag))?\s+create\s*'
    r'\([^)=]*\)(?:\s*\?)?(?:\s*"")?\s*=>\s*None\s*$',
    re.S,
)


class CheckError(Exception):
    """Raised when git inspection or repository lookup cannot run safely."""


def scan_pony_source(text: str, strip_strings: bool) -> str:
    """Strip Pony comments (nested /* */ and //), optionally emptying strings.

    Preserves newlines inside stripped block comments and multiline strings so
    line boundaries remain intact for line-scoped checks.
    """
    out: List[str] = []
    n = len(text)
    i = 0
    prev_char = ''

    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ''

        if ch == '/' and nxt == '/':
            i += 2
            while i < n and text[i] != '\n':
                i += 1
            prev_char = ' '
            continue

        if ch == '/' and nxt == '*':
            depth = 1
            i += 2
            out.append(' ')
            while i < n and depth > 0:
                c = text[i]
                c2 = text[i + 1] if i + 1 < n else ''
                if c == '/' and c2 == '*':
                    depth += 1
                    i += 2
                elif c == '*' and c2 == '/':
                    depth -= 1
                    i += 2
                else:
                    if c == '\n':
                        out.append('\n')
                    i += 1
            prev_char = ' '
            continue

        # Triple-quoted raw string / docstring (trailing extra quotes included).
        if text[i:i + 3] == '"""':
            start = i
            i += 3
            newlines = 0
            while i < n:
                if text[i:i + 3] == '"""':
                    i += 3
                    while i < n and text[i] == '"':
                        i += 1
                    break
                if text[i] == '\n':
                    newlines += 1
                i += 1
            if strip_strings:
                out.append('""' + ('\n' * newlines))
            else:
                out.append(text[start:i])
            prev_char = '"'
            continue

        if ch == '"':
            start = i
            i += 1
            newlines = 0
            while i < n:
                c = text[i]
                if c == '\\' and i + 1 < n:
                    if text[i + 1] == '\n':
                        newlines += 1
                    i += 2
                    continue
                if c == '"':
                    i += 1
                    break
                if c == '\n':
                    newlines += 1
                i += 1
            if strip_strings:
                out.append('""' + ('\n' * newlines))
            else:
                out.append(text[start:i])
            prev_char = '"'
            continue

        # Single-quoted character literal (distinct from identifier prime x').
        if ch == "'" and not (prev_char.isalnum() or prev_char in "_'"):
            start = i
            i += 1
            while i < n:
                c = text[i]
                if c == '\\' and i + 1 < n:
                    i += 2
                    continue
                if c == "'":
                    i += 1
                    break
                if c == '\n':
                    break
                i += 1
            if strip_strings:
                out.append("''")
            else:
                out.append(text[start:i])
            prev_char = "'"
            continue

        out.append(ch)
        prev_char = ch
        i += 1

    return ''.join(out)


def split_suite_dir(rel_path: str) -> Optional[Tuple[str, str, str]]:
    """Split `test/<suite>/<dir>/<rest>` into (suite, dir_rel, rest)."""
    norm = rel_path.replace('\\', '/')
    for suite in TEST_SUITES:
        prefix = suite + '/'
        if norm.startswith(prefix):
            tail = norm[len(prefix):]
            parts = tail.split('/', 1)
            if len(parts) == 2 and parts[0]:
                return suite, prefix + parts[0], parts[1]
    return None


def is_direct_pony_file(rest: str) -> bool:
    return '/' not in rest and rest.lower().endswith('.pony')


def is_test_directory(repo_root: Path, dir_rel: str) -> bool:
    """Return True if `dir_rel` holds at least one direct child `*.pony` file."""
    d = repo_root / dir_rel
    if not d.is_dir():
        return False
    for entry in d.iterdir():
        if entry.is_file() and entry.name.lower().endswith('.pony'):
            return True
    return False


def iter_dir_files(dir_path: Path) -> List[Path]:
    files: List[Path] = []
    for root, _, filenames in os.walk(str(dir_path)):
        for fn in filenames:
            files.append(Path(root) / fn)
    files.sort()
    return files


def has_conditional_use(stripped: str) -> bool:
    """Return True if any `use` declaration (single- or multi-line) has an `if` guard."""
    lines = stripped.splitlines()
    idx = 0
    while idx < len(lines):
        if not USE_DECL_RE.match(lines[idx]):
            idx += 1
            continue
        block = [lines[idx]]
        j = idx + 1
        while j < len(lines) and not TOP_DECL_RE.match(lines[j]):
            block.append(lines[j])
            j += 1
        if WORD_IF_RE.search('\n'.join(block)):
            return True
        idx = j
    return False


def has_target_dependence(dir_path: Path) -> bool:
    """Return True if `dir_path` depends on C code, ifdef, Platform, lib:, or conditional use."""
    if (dir_path / 'c-src').is_dir():
        return True

    for fpath in iter_dir_files(dir_path):
        low_name = fpath.name.lower()
        if any(low_name.endswith(ext) for ext in C_SOURCE_EXTS):
            return True
        if low_name.endswith('.pony'):
            raw = fpath.read_text(encoding='utf-8', errors='replace')
            no_comments = scan_pony_source(raw, strip_strings=False)
            if USE_LIB_RE.search(no_comments):
                return True
            stripped = scan_pony_source(raw, strip_strings=True)
            if TARGET_DEP_RE.search(stripped) or has_conditional_use(stripped):
                return True
    return False


def source_fingerprint(dir_path: Path) -> str:
    """Hash normalized Pony and C/C++ sources under `dir_path`."""
    h = hashlib.sha256()
    for fpath in iter_dir_files(dir_path):
        low_name = fpath.name.lower()
        rel = fpath.relative_to(dir_path).as_posix()
        if low_name.endswith('.pony'):
            raw = fpath.read_text(encoding='utf-8', errors='replace')
            no_comments = scan_pony_source(raw, strip_strings=False)
            normalized = ' '.join(no_comments.split())
            h.update(rel.encode('utf-8'))
            h.update(b'\0')
            h.update(normalized.encode('utf-8'))
            h.update(b'\0')
        elif any(low_name.endswith(ext) for ext in C_SOURCE_EXTS):
            raw = fpath.read_text(encoding='utf-8', errors='replace')
            normalized = ' '.join(raw.split())
            h.update(rel.encode('utf-8'))
            h.update(b'\0')
            h.update(normalized.encode('utf-8'))
            h.update(b'\0')
    return h.hexdigest()


def is_empty_main_program(dir_path: Path) -> bool:
    """Return True if `dir_path` is a runnable program with only empty Main."""
    if (dir_path / 'c-src').is_dir():
        return False

    direct_pony: List[Path] = []
    for entry in sorted(dir_path.iterdir()):
        low = entry.name.lower()
        if entry.is_file():
            if low in CHECK4_EXEMPT_FILES:
                return False
            if low.endswith('.pony'):
                direct_pony.append(entry)

    all_pony: List[Path] = []
    for fpath in iter_dir_files(dir_path):
        low = fpath.name.lower()
        if any(low.endswith(ext) for ext in C_SOURCE_EXTS):
            return False
        if low.endswith('.pony'):
            all_pony.append(fpath)

    if not direct_pony:
        return False

    direct_set = set(direct_pony)
    stripped_direct_sources: List[str] = []
    for fpath in all_pony:
        raw = fpath.read_text(encoding='utf-8', errors='replace')
        stripped = scan_pony_source(raw, strip_strings=True)
        if FFI_OR_INIT_RE.search(stripped):
            return False
        if fpath in direct_set:
            stripped_direct_sources.append(stripped)

    found_main = False
    for stripped in stripped_direct_sources:
        lines = stripped.splitlines()
        idx = 0
        while idx < len(lines):
            m = ACTOR_MAIN_RE.match(lines[idx])
            if m is None:
                idx += 1
                continue
            found_main = True
            tail = m.group('tail').strip()
            if tail:
                # `actor Main is SomeTrait` or type params / extra tokens.
                return False
            body_lines: List[str] = []
            j = idx + 1
            while j < len(lines):
                if TOP_DECL_RE.match(lines[j]):
                    break
                body_lines.append(lines[j])
                j += 1
            body = '\n'.join(body_lines).strip()
            if not EMPTY_CREATE_RE.match(body):
                return False
            idx = j

    return found_main


def parse_diff_z(data: bytes) -> List[Tuple[str, str, Optional[str]]]:
    """Parse `git diff -M -z --name-status` output into (status, path, old)."""
    tokens = data.split(b'\0')
    records: List[Tuple[str, str, Optional[str]]] = []
    i = 0
    while i < len(tokens):
        if not tokens[i]:
            i += 1
            continue
        status = tokens[i].decode('utf-8', errors='replace')
        i += 1
        if status.startswith('R') or status.startswith('C'):
            if i + 1 >= len(tokens):
                raise CheckError('Malformed git diff -z rename/copy record')
            old_path = tokens[i].decode('utf-8', errors='replace')
            new_path = tokens[i + 1].decode('utf-8', errors='replace')
            if not old_path or not new_path:
                raise CheckError('Malformed git diff -z rename/copy record')
            i += 2
            records.append((status, new_path, old_path))
        else:
            if i >= len(tokens):
                raise CheckError('Malformed git diff -z status record')
            path = tokens[i].decode('utf-8', errors='replace')
            if not path:
                raise CheckError('Malformed git diff -z status record')
            i += 1
            records.append((status, path, None))
    return records


def check_changes(
    repo_root: Path,
    existing_dirs: Set[str],
    diff_records: Sequence[Tuple[str, str, Optional[str]]],
    allow_many: bool = False,
    max_new_dirs: int = DEFAULT_MAX_NEW_DIRS,
) -> List[str]:
    """Run all 4 placement guardrails and return human-readable violations."""
    violations: List[str] = []

    candidate_new_dirs: Set[str] = set()
    renamed_from_suite_dirs: Dict[str, str] = {}
    full_ce_events: List[Tuple[str, str, Optional[str]]] = []

    for status, new_path, old_path in diff_records:
        if status == 'D':
            continue
        split = split_suite_dir(new_path)
        if split is None:
            continue
        suite, dir_rel, rest = split

        if status.startswith('R') and old_path is not None:
            old_split = split_suite_dir(old_path)
            if (
                old_split is not None
                and is_direct_pony_file(rest)
                and is_direct_pony_file(old_split[2])
                and not is_test_directory(repo_root, old_split[1])
            ):
                renamed_from_suite_dirs[dir_rel] = old_split[1]

        if dir_rel not in existing_dirs:
            candidate_new_dirs.add(dir_rel)

        if (
            suite == FULL_PROGRAM_SUITE
            and '/' not in rest
            and rest.lower() == 'expected-compile-errors.txt'
            and (status == 'A' or status.startswith('R') or status.startswith('C'))
        ):
            full_ce_events.append((status, dir_rel, old_path))

    # Exempt only renames of an existing expected-compile-errors.txt within
    # the same directory or as part of a whole-directory rename inside
    # test/full-program-tests/. Additions, copies, cross-suite moves, and
    # recycled .txt renames from unrelated deleted dirs are flagged.
    added_full_ce_dirs: Set[str] = set()
    for status, dir_rel, old_path in full_ce_events:
        if status == 'A' or status.startswith('C') or old_path is None:
            added_full_ce_dirs.add(dir_rel)
            continue
        old_split = split_suite_dir(old_path)
        is_same_suite_ce = (
            old_split is not None
            and old_split[0] == FULL_PROGRAM_SUITE
            and '/' not in old_split[2]
            and old_split[2].lower() == 'expected-compile-errors.txt'
        )
        is_same_or_renamed_dir = (
            old_split is not None
            and (
                old_split[1] == dir_rel
                or renamed_from_suite_dirs.get(dir_rel) == old_split[1]
            )
        )
        if not (is_same_suite_ce and is_same_or_renamed_dir):
            added_full_ce_dirs.add(dir_rel)

    strictly_new_dirs = sorted(
        d for d in candidate_new_dirs
        if d not in renamed_from_suite_dirs and is_test_directory(repo_root, d)
    )

    if not allow_many and len(strictly_new_dirs) > max_new_dirs:
        listed = ', '.join(strictly_new_dirs[:8])
        if len(strictly_new_dirs) > 8:
            listed += ', ...'
        violations.append(
            '[new-dir-cap] PR adds {} new program-test directories (limit {}): '
            '{}. Put compile-error/compile-only tests in test/libponyc/, '
            'runtime option tests in test/libponyrt/, or add cases to an '
            'existing program for the same area (see test/README.md#where-to-put-a-new-test; '
            'apply the `allow-many-program-tests` PR label if an exception is '
            'justified).'.format(len(strictly_new_dirs), max_new_dirs, listed)
        )

    for dir_rel in sorted(added_full_ce_dirs):
        dir_path = repo_root / dir_rel
        if dir_path.is_dir() and not has_target_dependence(dir_path):
            violations.append(
                '[full-program-compile-error] {}: target-independent '
                'expected-compile-errors.txt test does not belong in '
                'test/full-program-tests/. Move it to test/libponyc/ (or '
                'test/frontend-programs/ if it requires real stdlib packages); '
                'see test/README.md#where-to-put-a-new-test.'.format(dir_rel)
            )

    by_hash: Dict[str, List[str]] = {}
    for dir_rel in strictly_new_dirs:
        dir_path = repo_root / dir_rel
        has_args = any(
            e.is_file() and e.name.lower() == 'program-args.txt'
            for e in dir_path.iterdir()
        )
        if not has_args:
            continue
        fp = source_fingerprint(dir_path)
        by_hash.setdefault(fp, []).append(dir_rel)
    for dirs in by_hash.values():
        if len(dirs) >= 2:
            violations.append(
                '[duplicate-program-args] {} have identical normalized source '
                'and each uses program-args.txt. Test runtime options in '
                'test/libponyrt/ or use one self-spawning program modeled on '
                'test/full-program-tests/array-length-too-large; see '
                'test/README.md#where-to-put-a-new-test.'.format(
                    ', '.join(dirs)
                )
            )

    for dir_rel in strictly_new_dirs:
        dir_path = repo_root / dir_rel
        if is_empty_main_program(dir_path):
            violations.append(
                '[empty-main] {}: runnable program only defines '
                '`new create(...) => None` with no runtime assertions. Move '
                'compile-only checks to test/libponyc/ (or add a runtime '
                'assertion in Main if runtime execution matters); see '
                'test/README.md#where-to-put-a-new-test.'.format(dir_rel)
            )

    return violations


def run_git(repo_root: Path, args: Sequence[str]) -> bytes:
    proc = subprocess.run(
        ['git'] + list(args),
        cwd=str(repo_root),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    if proc.returncode != 0:
        stderr = proc.stderr.decode('utf-8', errors='replace').strip()
        raise CheckError(
            'git {} failed (exit {}): {}'.format(' '.join(args), proc.returncode, stderr)
        )
    return proc.stdout


def resolve_effective_base(repo_root: Path, base_ref: str) -> str:
    out = run_git(repo_root, ['rev-parse', '--verify', '--quiet', base_ref + '^{commit}'])
    base_commit = out.decode('utf-8', errors='replace').strip()
    if not base_commit:
        raise CheckError('Invalid --base commit: {}'.format(base_ref))

    mb_out = run_git(repo_root, ['merge-base', base_commit, 'HEAD'])
    mb = mb_out.decode('utf-8', errors='replace').strip()
    if not mb:
        raise CheckError('No merge-base between {} and HEAD'.format(base_ref))
    return mb


def list_existing_dirs(repo_root: Path, base_commit: str) -> Set[str]:
    suite_paths = [s + '/' for s in TEST_SUITES]
    out = run_git(
        repo_root,
        ['ls-tree', '-d', '-z', '--name-only', base_commit] + suite_paths,
    )
    existing: Set[str] = set()
    for raw in out.split(b'\0'):
        if not raw:
            continue
        path = raw.decode('utf-8', errors='replace').rstrip('/')
        if path:
            existing.add(path)
    return existing


def run_repo_check(
    repo_root: Path,
    base_ref: str,
    allow_many: bool = False,
    max_new_dirs: int = DEFAULT_MAX_NEW_DIRS,
) -> List[str]:
    effective_base = resolve_effective_base(repo_root, base_ref)
    existing_dirs = list_existing_dirs(repo_root, effective_base)
    diff_bytes = run_git(
        repo_root,
        ['diff', '-M', '-z', '--name-status', effective_base, 'HEAD'],
    )
    records = parse_diff_z(diff_bytes)
    return check_changes(
        repo_root=repo_root,
        existing_dirs=existing_dirs,
        diff_records=records,
        allow_many=allow_many,
        max_new_dirs=max_new_dirs,
    )


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description='Check new program-test directories against placement rules.'
    )
    parser.add_argument('--base', required=True, help='Base git ref or commit SHA')
    parser.add_argument(
        '--repo-root',
        default='.',
        help='Path to the git repository root (default: current directory)',
    )
    parser.add_argument(
        '--allow-many',
        action='store_true',
        help='Skip the >max-new-dirs check (e.g., when PR has allow-many-program-tests label)',
    )
    parser.add_argument(
        '--max-new-dirs',
        type=int,
        default=DEFAULT_MAX_NEW_DIRS,
        help='Maximum new program-test directories per PR without --allow-many (default: 3)',
    )
    args = parser.parse_args(argv)

    try:
        violations = run_repo_check(
            repo_root=Path(args.repo_root).resolve(),
            base_ref=args.base,
            allow_many=args.allow_many,
            max_new_dirs=args.max_new_dirs,
        )
    except CheckError as exc:
        sys.stderr.write('error: {}\n'.format(exc))
        return 2

    if violations:
        for v in violations:
            sys.stderr.write(v + '\n')
        return 1

    print('check_program_tests: ok')
    return 0


if __name__ == '__main__':
    sys.exit(main())
