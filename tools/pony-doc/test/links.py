"""Run with python3 tools/pony-doc/test/links.py build/debug/pony-doc."""

import json
import os
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def check(binary, root):
    package = root / 'fruit'
    package.mkdir()
    tests = root / 'test'
    tests.mkdir()
    (tests / 'test.pony').write_text('primitive Helper\n')
    dep = root / '_corral' / 'lib'
    tree = dep / 'tree'
    tree.mkdir(parents=True)
    (root / 'corral.json').write_text(json.dumps({'packages': ['fruit']}))
    (dep / 'corral.json').write_text(json.dumps({
        'packages': ['tree'], 'info': {'documentation_url': 'https://example.org/docs/'},
    }))
    (tree / 'tree.pony').write_text(r'''primitive Tree
primitive \nodoc\ Leaf
''')
    source = package / 'fruit.pony'
    source.write_text(r'''"""
Try [term](term--index.md).
"""
use "tree"
use "test"

primitive \nodoc\ Hidden
primitive _Secret
class Apple
  """
  Read [missing](fruit-Unknown.md) and [secret](fruit-_Secret.md).
  See [here](./fruit-Apple.md#pick) and [tree](tree-Tree.md).
  See [hidden](tree-Leaf.md).
  [tests](test--index.md) and [helper](test-Helper.md).
  [docs](fruit-Guide.v2.md) and [more](fruit-User_Guide.md).
  [guide](user-Guide.md) [web](https://example.org/fruit-Unknown.md)
  ![image](fruit-Image.md) \[literal](fruit-Escaped.md)
  `[code](fruit-Inline.md)`

  > ~~~
  > [quoted](fruit-Quoted.md)
  > ~~~

  >     [code](fruit-IndentedQuote.md)

  - ~~~
    [code](fruit-FencedList.md)
    ~~~

  - list

        [code](fruit-IndentedList.md)

      - [nested](fruit-Nested.md)

  ~~~
  > ~~~
  [example](fruit-Code.md)
  ~~~
  [real](fruit-After.md)

  ```example```
  \![real](fruit-EscapedBang.md)

  -    item

        [real](fruit-Padded.md)
  """
  let count: U8 = 0
    """[field](fruit-MissingField.md)"""
  fun pick(): Hidden =>
    """[method](fruit-MissingMethod.md)"""
    Hidden
  fun leaf(): Leaf => Leaf
  fun tree(): Tree => Tree

actor Picker
  new create() =>
    """[ctor](fruit-Ctor.md)"""
    None
  be collect() =>
    """[behaviour](fruit-Behaviour.md)"""
    None
''')
    env = dict(os.environ, PONYPATH=os.pathsep.join(map(str, [root, dep])))

    def run(backend, label, *options, fail=False):
        out = root / backend / label
        out.mkdir(parents=True)
        result = subprocess.run(
            [binary, '-b', backend, '-o', out, *options, package],
            env=env, capture_output=True, text=True, check=False)
        if fail:
            assert result.returncode and not list(out.iterdir()), result
            return result.stderr
        assert result.returncode == 0 and not result.stderr, result
        if backend == 'info':
            return (out / 'fruit.info').read_text()
        pages = out / ('fruit-docs/docs' if backend == 'mkdocs' else 'fruit-starlight/src/content/docs')
        return '\n'.join((pages / name).read_text() for name in ('fruit--index.md', 'fruit-Apple.md'))

    for backend in ['mkdocs', 'starlight', 'info']:
        text = run(backend, 'default')
        assert 'Try term.' in text and 'Read missing and secret.' in text
        assert 'fruit-Hidden' not in text and 'tree-Leaf' not in text
        assert 'Hidden val' in text and 'Leaf val' in text
        assert '[here](./fruit-Apple.md#pick)' in text or '[here](fruit-Apple.md#pick)' in text
        assert 'tests and helper.' in text and '- nested' in text
        assert 'fruit-MissingField.md' not in text and 'fruit-MissingMethod.md' not in text
        if backend != 'info':
            for name in ['Hidden', 'Leaf']:
                assert f'#### Returns\n\n* {name} val' in text
        assert 'fruit-After.md' not in text
        for name in ['Image', 'Escaped', 'Inline', 'Code', 'Quoted', 'Guide.v2', 'User_Guide',
                     'IndentedQuote', 'IndentedList', 'FencedList']:
            assert f'fruit-{name}.md' in text
        assert '[guide](user-Guide.md)' in text
        assert 'https://example.org/fruit-Unknown.md' in text
        private = run(backend, 'private', '--include-private')
        assert '[secret](fruit-_Secret.md)' in private
        errors = run(backend, 'strict', '--strict-links', fail=True)
        for origin, page in [('fruit', 'term--index'), ('fruit-Apple', 'fruit-Unknown'),
                             ('fruit-Apple.count', 'fruit-MissingField'),
                             ('fruit-Apple.pick', 'fruit-MissingMethod')]:
            assert f'{origin}: unresolved API link {page}.md' in errors, errors
        for dest in ['fruit-Padded', 'fruit-EscapedBang', 'fruit-After', 'test--index', 'test-Helper',
                     'fruit-Nested', 'fruit-_Secret', 'tree-Leaf',
                     'fruit-Ctor', 'fruit-Behaviour']:
            assert f'unresolved API link {dest}.md' in errors, errors
        for dest in ['user-Guide', 'fruit-Code', 'fruit-Guide.v2', 'fruit-User_Guide', 'fruit-Quoted',
                     'fruit-Image', 'fruit-Inline', 'fruit-Escaped', 'fruit-Apple', 'tree-Tree']:
            assert f'unresolved API link {dest}.md' not in errors, errors
        for url in ['./fruit-Apple.md#pick', 'https://example.org/fruit-Unknown.md',
                    'fruit-IndentedQuote.md', 'fruit-IndentedList.md', 'fruit-FencedList.md']:
            assert f'unresolved API link {url}' not in errors, errors
        external = run(backend, 'external', '--corral-dir', root)
        assert 'tree-Leaf' not in external
        if backend != 'info':
            assert '[tree](https://example.org/docs/tree-Tree/)' in external
        else:
            assert 'tree-Tree' not in external

    source.write_text('''use "builtin_test"
primitive Apple
  """[tests](builtin_test--index.md)"""
''')
    rendered = run('mkdocs', 'stdlib-default', '--external', 'link')
    assert 'builtin_test--index' not in rendered
    errors = run('mkdocs', 'stdlib-test', '--external', 'link', '--strict-links', fail=True)
    assert 'unresolved API link builtin_test--index.md' in errors, errors

    source.write_text('''use "tree"
primitive _Secret
class Apple
  """
  [private](fruit-_Secret.md) [tree](tree-Tree.md) [guide](fruit-User_Guide.md)
  ![image](fruit-Image.md) `[code](fruit-Code.md)`
  """
  fun tree(): Tree => Tree
''')
    for backend in ['mkdocs', 'starlight']:
        args = ['--corral-dir', root, '--strict-links']
        run(backend, 'valid', *args, '--include-private')
        errors = run(backend, 'hidden', *args, fail=True)
        assert 'fruit-_Secret.md' in errors and 'tree-Tree.md' not in errors, errors
        errors = run(backend, 'omit', *args, '--include-private', '--external', 'omit', fail=True)
        assert 'tree-Tree.md' in errors and 'fruit-_Secret.md' not in errors, errors

    source.write_text(r'''primitive \nodoc\ Hidden
primitive Visible
  """[self](fruit-Visible.md)"""
  fun value(): Hidden => Hidden
''')
    for backend in ['mkdocs', 'starlight', 'info']:
        result = subprocess.run(
            [binary, '-b', backend, '-o', root, '--external', 'omit', '--strict-links', package],
            capture_output=True, text=True, check=False)
        assert result.returncode == 0, result


def check_module_paths(binary, root):
    name = 'fruit]~#1)&'
    package = root / name
    package.mkdir()
    (package / 'a#%23.pony').write_text('trait Fruit\nprimitive Apple is Fruit\n')
    subprocess.run([binary, '--external', 'omit', '-o', root, package], check=True)
    site = root / f'{name}-docs'
    docs = site / 'docs'
    nav = (site / 'mkdocs.yml').read_text()
    assert f'"{name}-Apple.md"' in nav
    assert f'"src/{name}/a#%23.md"' in nav
    assert (docs / 'src' / name / 'a#%23.md').is_file()
    target = 'fruit%5D%7E%231%29%26'
    label = r'fruit\]~#1)&amp;'
    assert f'[{label}]({target}--index.md)' in (docs / 'index.md').read_text()
    module = (docs / f'{name}--index.md').read_text()
    assert f'[primitive Apple]({target}-Apple.md)' in module
    assert f'[trait Fruit]({target}-Fruit.md)' in module
    apple = (docs / f'{name}-Apple.md').read_text()
    assert f'[Fruit]({target}-Fruit.md)' in apple
    assert f'[[Source]](src/{target}/a%23%2523.md#L-0-2)' in apple
    fruit = (docs / f'{name}-Fruit.md').read_text()
    assert f'[{label}-Apple]({target}-Apple.md)' in fruit

    subprocess.run([binary, '-b', 'starlight', '--external', 'omit', '-o', root, package], check=True)
    pages = root / f'{name}-starlight/src/content/docs'
    fruit = (pages / 'fruit~5D~7E~231~29~26-Fruit.md').read_text()
    label = r'fruit\]\~#1)&amp;'
    assert f'[{label}-Apple]({target}-Apple.md)' in fruit

    # Docstrings refer to the literal filename. Encode only the resolved path.
    package = root / 'fruit%231'
    package.mkdir()
    (package / 'a.pony').write_text(
        'primitive Apple\n  """See [self](fruit%231-Apple.md#apple)."""\n')
    subprocess.run([binary, '--external', 'omit', '-o', root, package], check=True)
    apple = (root / 'fruit%231-docs/docs/fruit%231-Apple.md').read_text()
    assert '[self](fruit%25231-Apple.md#apple)' in apple


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        binary = Path(sys.argv[1]).resolve()
        check(binary, Path(directory))
        check_module_paths(binary, Path(directory))
