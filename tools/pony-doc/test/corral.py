"""Run with python3 tools/pony-doc/test/corral.py build/debug/pony-doc."""

import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def manifest(root, packages, url=None):
    info = {'documentation_url': url} if url else {}
    (root / 'corral.json').write_text(json.dumps({'packages': packages, 'info': info}))


def check(binary, root):
    package = root / 'fruit'
    dep = root / '_corral' / 'dep'
    for directory, source in (
        (package / 'a-b', 'primitive Dash'),
        (package / 'a/b', 'primitive Slash'),
        (root / 'fruit-a-b-2', 'primitive Reserved'),
        (package / 'helper', 'primitive Helper'),
        (root / 'fruitcake', 'primitive Cake'),
        (dep / 'nested' / 'tree', 'primitive Tree\n  """[tree](tree-Tree.md#height)"""'),
        (dep / 'fruit.test', 'primitive Dot'),
        (dep / 'x-y', 'primitive Ambiguous'),
        (dep / 'x/y', 'primitive Other'),
        (package / 'nested-tree', 'primitive Local'),
    ):
        directory.mkdir(parents=True)
        (directory / 'main.pony').write_text(source + '\n')
    manifest(dep, ['nested/tree', 'fruit.test', 'x-y', 'x/y'], 'https://dep.example/api')
    manifest(root, ['fruit', 'fruit/nested-tree', 'fruit/a-b', 'fruit/a/b'], 'https://docs.example/fruit')
    (package / 'red apple.pony').write_text('''
use "nested/tree"
use "fruit.test"
use "x-y"
use "./helper"
use "./nested-tree"
use "fruitcake"
use "./a-b"
use "./a/b"
use "fruit-a-b-2"

primitive _Private
class Apple
  """
  See [tree](nested-tree-Tree.md#height) and [local](fruit-nested-tree-Local.md).

  `[tree](nested-tree-Tree.md)`

  ````markdown
  ```pony
  // [tree](nested-tree-Tree.md)
  ```
  ````

  [Slash](fruit-a-b-3-Slash.md) and [Reserved](fruit-a-b-2-Reserved.md).

  Read [module](./nested-tree--index.md#types).
  """
  let count: U8 = 0
  fun pick[A: Stringable](number: U8, arg: A): A => arg
  fun slash(): Slash => Slash
  fun dash(): Dash => Dash
  fun tree(): Tree => Tree
  fun dot(): Dot => Dot
  fun another(): Ambiguous => Ambiguous
  fun cake(): Cake => Cake
  fun helper(): Helper => Helper
  fun local(): Local => Local
  fun weight(): U8 => 1
class Basket[A: Any #any*]
type Weight is U8
''')
    env = dict(os.environ, PONYPATH=os.pathsep.join(map(str, [dep, root])))

    def run(backend, out, *args, target=package, error=None):
        out.mkdir(parents=True, exist_ok=True)
        cmd = [binary, '-b', backend, '-o', out, *args, target]
        result = subprocess.run(cmd, check=False, env=env, text=True, stderr=subprocess.PIPE)
        if error:
            assert result.returncode and error in result.stderr, result
        else:
            assert result.returncode == 0, result.stderr

    corral = ['--corral-dir', root]
    for backend in ['mkdocs', 'starlight', 'info']:
        web = backend != 'info'
        astro = backend == 'starlight'
        for policy in ['default', 'include', 'omit', 'link']:
            out = root / policy
            options = [] if policy == 'default' else ['--external', policy]
            if not web and policy == 'link':
                run(backend, out, *corral, *options, error='does not support')
                continue
            run(backend, out, *corral, *options)
            include = policy == 'include'
            link = policy in ['link', 'default']
            if not web:
                manual = (out / 'fruit.info').read_text()
                assert ('Node: builtin-U8' in manual) == include
                apple = manual.split('Node: fruit-Apple,', 1)[1].split('\x1f', 1)[0]
                assert 'local(): *note Local: fruit-nested-tree-Local.' in apple
                weight = '*note U8: builtin-U8.' if include else 'U8'
                assert f'weight(): {weight}' in apple
                assert f'let count: {weight}' in apple
                assert f'number: {weight}' in apple
                bound = '*note Stringable: builtin-Stringable.' if include else 'Stringable'
                assert f'pick[A: {bound}' in apple
                alias = manual.split('Node: fruit-Weight,', 1)[1].split('\x1f', 1)[0]
                assert f'Type Alias For\n\n  {weight}' in alias
                continue
            site = out / ('fruit-starlight' if astro else 'fruit-docs')
            pages = site / ('src/content/docs' if astro else 'docs')
            nav = (site / ('site.json' if astro else 'mkdocs.yml')).read_text()
            assert 'https://docs.example/fruit/' in nav
            home = (pages / 'index.md').read_text()
            for listing in [nav, home]:
                assert 'fruit/nested-tree' in listing
                assert ('fruit/helper' in listing) == include
                assert ('builtin' in listing) == include
            assert (pages / 'src/builtin').exists() == include
            tree = pages / 'nested-tree-Tree.md'
            assert tree.exists() == include
            assert not (pages / 'fruit-_Private.md').exists()
            apple = (pages / 'fruit-Apple.md').read_text()
            assert ('# Apple' in apple) != astro
            assert 'src/fruit/red%20apple.md' in apple
            if not astro:
                assert 'src/fruit/red apple.md' in nav
                assert (pages / 'src/fruit/red apple.md').is_file()
            assert '[Local](fruit-nested-tree-Local.md)' in apple
            assert ('[U8](builtin-U8.md)' in apple) == include
            assert ('[U8](https://stdlib.ponylang.io/builtin-U8/)' in apple) == link
            assert ('[Tree](https://dep.example/api/nested-tree-Tree/)' in apple) == link
            assert ('[tree](https://dep.example/api/nested-tree-Tree/#height)' in apple) == link
            assert '// [tree](nested-tree-Tree.md)' in apple
            assert '`[tree](nested-tree-Tree.md)`' in apple
            assert r'#any\*' in (pages / 'fruit-Basket.md').read_text()
            if link:
                assert 'Read [module](https://dep.example/api/nested-tree--index/#types).' in apple
            elif include:
                assert '#### Returns\n\n* [Tree](nested-tree-Tree.md)' in apple
                assert 'See [tree](nested-tree-Tree.md#height) and [local](fruit-nested-tree-Local.md).' in apple
            else:
                assert 'See tree and [local](fruit-nested-tree-Local.md).' in apple
                assert 'Read module.' in apple
                assert '#### Returns\n\n* Tree ' in apple
            if not include:
                assert '[Slash](fruit-a-b-2-Slash.md) and Reserved.' in apple
                assert '[Dash](fruit-a-b-Dash.md)' in apple
                for name in ['Helper', 'Cake', 'Dot', 'Ambiguous']:
                    assert f'#### Returns\n\n* {name} ' in apple and f'[{name}](' not in apple
        if web:
            run(backend, root, '--corral-dir', dep, target=dep / 'nested/tree')
            pages = root / ('tree-starlight/src/content/docs' if astro else 'tree-docs/docs')
            tree = pages / 'nested-tree-Tree.md'
            assert '[tree](nested-tree-Tree.md#height)' in tree.read_text()
            run(backend, root, '--corral-dir', dep, target=dep / 'fruit.test')
            dot = root / ('fruit.test-starlight/src/content/docs' if astro else 'fruit.test-docs/docs')
            assert (dot / ('fruit~2Etest-Dot.md' if astro else 'fruit.test-Dot.md')).exists()

    run('mkdocs', root / 'all')
    assert (root / 'all/fruit-docs/docs/builtin-U8.md').exists()
    for policy in ['link', 'omit']:
        for selection in [[], corral]:
            run('mkdocs', root / 'all', *selection, '--external', policy,
                error='fresh output')
        out = root / ('tree-' + policy)
        run('mkdocs', out, '--external', policy, '--include-private')
        pages = out / 'fruit-docs/docs'
        assert (pages / 'fruit-_Private.md').exists()
        assert (pages / 'fruit-helper-Helper.md').exists()
        assert not (pages / 'fruitcake-Cake.md').exists()
        assert ('stdlib.ponylang.io' in (pages / 'fruit-Apple.md').read_text()) == (policy == 'link')

    run('info', root, '--external', 'other', error='--external')
    run('info', root, '--corral-dir', package, error='corral.json')
    for flag, value in [('--external', 'omit'), ('--corral-dir', root)]:
        run('info', root, flag, '', error=flag)
        run('info', root, flag + '=', error=flag)
        run('info', root, flag, value, flag, value, error=flag)
    for url in ['invalid', 'ftp://example.org/', 'https://user@example.org/',
                'https://example.org/?a', 'https://example.org/#fragment',
                'https://docs%.example/', 'https://example.org/%xx', 'https://999.1.2.3/']:
        manifest(root, ['fruit'], url)
        run('info', root, *corral, error='documentation_url')
    for path in ['../sibling', 'fruit//sub', 'fruit/..', 1]:
        manifest(root, ['fruit', path])
        run('info', root, *corral, error='packages array')
    manifest(root, ['missing'])
    run('info', root, *corral, error='no loaded packages')
    manifest(dep, ['nested/tree'])
    run('mkdocs', root / 'unknown', '--corral-dir', dep, target=dep / 'nested/tree')
    (dep / '_corral').write_text('not a directory')
    run('mkdocs', root, '--corral-dir', dep, target=dep / 'nested/tree', error='_corral')
    for mode in ['include', 'omit']:
        run('info', root, '--corral-dir', dep, '--external', mode, target=dep / 'nested/tree')
    manifest(root, ['fruit'], 'https://127.0.0.1/path%2B/')
    manifest(dep, ['nested/tree'], 'https://999.1.2.3/')
    run('mkdocs', root / 'unknown', *corral)
    apple = (root / 'unknown/fruit-docs/docs/fruit-Apple.md').read_text()
    assert '#### Returns\n\n* Tree ' in apple and '[Tree](' not in apple


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
