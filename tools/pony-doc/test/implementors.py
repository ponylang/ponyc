"""Run with python3 tools/pony-doc/test/implementors.py build/debug/pony-doc."""

import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def check(binary, root):
    fruit = root / 'fruit'
    fruit.mkdir()
    (fruit / 'fruit.pony').write_text(r'''use other = "tree"

trait Named
  fun name(): String

trait Fruit is Named

interface Get[A]
  fun pick(): A

interface Ripe
  fun pick(): U32
  fun ripe(): Bool

class Apple is Fruit
  fun name(): String => "apple"
  fun pick(): U32 => 1

type Alias is Apple

primitive Wrong
  fun pick(x: U32): U32 => x

primitive \nodoc\ Hidden
  fun pick(): U32 => 2

primitive _Private
  fun pick(): U32 => 3
''')
    tree = root / 'tree'
    tree.mkdir()
    (tree / 'tree.pony').write_text('primitive Apple\n  fun pick(): U32 => 4\n')
    (root / 'corral.json').write_text(json.dumps({'packages': ['fruit', 'tree']}))

    def run(backend, private, external=False):
        out = root / backend / ('external' if external else str(private))
        out.mkdir(parents=True)
        args = ['--include-private'] if private else []
        if external:
            args.extend(['--external', 'omit'])
        else:
            args.extend(['--corral-dir', root])
        result = subprocess.run(
            [binary, '-b', backend, '-o', out, *args, fruit],
            env=dict(os.environ, PONYPATH=str(root)), text=True, capture_output=True, check=False)
        assert result.returncode == 0, result

        def page(name):
            if backend == 'info':
                nodes = (out / 'fruit.info').read_text().split('\x1f')
                return next(n for n in nodes if f'Node: fruit-{name},' in n)
            path = 'fruit-docs/docs' if backend == 'mkdocs' else 'fruit-starlight/src/content/docs'
            return (out / path / f'fruit-{name}.md').read_text()

        def links(name):
            text = page(name)
            assert 'Known implementors' in text, text
            return text.split('Known implementors\n\n')[1].split('\n\n')[0].strip().splitlines()

        def link(target):
            if backend == 'info':
                return f'*note {target}: {target}.'
            label = target.replace('_', r'\_')
            return f'* [{label}]({target}.md)'

        expected = ['fruit-Apple', 'fruit-Ripe']
        if private:
            expected.append('fruit-_Private')
        if not external:
            expected.append('tree-Apple')
        for name, targets in [('Get', expected), ('Named', ['fruit-Apple', 'fruit-Fruit']),
                              ('Fruit', ['fruit-Apple'])]:
            actual = [line.strip() for line in links(name)]
            assert actual == list(map(link, targets)), (backend, name, actual)
        for name in ['Apple', 'Ripe', 'Alias']:
            assert 'Known implementors' not in page(name)

    def special(name, backend):
        package = root / name
        package.mkdir()
        (package / 'fruit.pony').write_text('trait Fruit\nprimitive Apple is Fruit\n')
        subprocess.run([binary, '-b', backend, '--external', 'omit', '-o', root, package],
                       check=True)
        if backend == 'info':
            return (root / f'{name}.info').read_text()
        return (root / f'{name}-docs/docs/{name}-Fruit.md').read_text()

    page = special('fruit#1)&', 'mkdocs')
    assert '[fruit#1)&amp;-Apple](fruit%231%29%26-Apple.md)' in page
    if os.name != 'nt':
        page = special('fruit<', 'mkdocs')
        assert '[fruit&lt;-Apple](fruit%3C-Apple.md)' in page
        info = special('fruit: red', 'info')
        assert '*note fruit- red-Apple: fruit: red-Apple.' in info

    for backend in ['mkdocs', 'starlight', 'info']:
        run(backend, False)
        run(backend, True)
        run(backend, False, True)


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
