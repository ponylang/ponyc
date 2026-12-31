"""Run with python3 tools/pony-doc/test/starlight.py build/debug/pony-doc.

This integration test needs Node.js, npm and access to the npm registry.
"""

import re
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory


def check(pony_doc, root):
    package = root / 'fruit].test'
    package.mkdir()
    (package / 'index.pony').write_text('primitive Core\n')
    (package / '_green apple.pony').write_text('''
class Apple
  """
  See [weight](fruit].test-Apple.md#weight) or [Pear](fruit].test-_Pear.md).

  ```pony
  // [Example](fruit].test-Apple.md)
  ```
  """
  fun weight(): U8 => 1

primitive _Pear

interface Weighed
  fun weight(): U8
''', encoding='utf-8')
    site = root / 'fruit].test-starlight'
    dist = site / 'dist'

    def generate(*options):
        subprocess.run([pony_doc, '--backend', 'starlight', *options,
                        '-o', root, package], check=True)

    def build():
        subprocess.run(['npm', 'run', 'build', '--', '--base', '/api'],
                       cwd=site, check=True)

    generate('--include-private')
    subprocess.run(['npm', 'install'], cwd=site, check=True)
    build()
    private = dist / 'fruit~5D~2Etest-_Pear/index.html'
    assert private.exists()
    page = dist / 'fruit~5D~2Etest-Apple/index.html'
    pear_link = 'href="../fruit~5D~2Etest-_Pear/"'
    assert pear_link in page.read_text(encoding='utf-8')
    weighed = (dist / 'fruit~5D~2Etest-Weighed/index.html').read_text(encoding='utf-8')
    assert 'Known implementors' in weighed
    assert 'href="../fruit~5D~2Etest-Apple/">fruit].test-Apple</a>' in weighed
    user_file = site / 'notes.txt'
    user_file.write_text('keep')
    generate()
    build()
    assert user_file.read_text() == 'keep'
    assert not private.exists()
    apple = page.read_text(encoding='utf-8')
    assert pear_link not in apple
    assert 'href="../fruit~5D~2Etest-Apple/#weight"' in apple
    assert 'id="weight"' in apple
    assert 'href="../builtin-U8/"' in apple
    assert 'href="../src/fruit~5D_test/_green~20apple/#L-0-2"' in apple
    assert '[Example](fruit].test-Apple.md)' in apple
    assert 'href="../src/fruit~5D_test/_green~20apple/#L-0-10"' in apple
    core = (dist / 'fruit~5D~2Etest-Core/index.html').read_text(encoding='utf-8')
    assert 'href="../src/fruit~5D_test/~69ndex/#L-0-1"' in core
    assert (dist / 'src/fruit~5D_test/~69ndex/index.html').exists()
    path = dist / 'src/fruit~5D_test/_green~20apple/index.html'
    source = path.read_text(encoding='utf-8')
    line = source.split('id="L-0-2"', 1)[1].split('id="L-0-3"', 1)[0]
    assert 'class Apple' in re.sub('<[^>]+>', '', line)
    method = source.split('id="L-0-10"', 1)[1].split('id="L-0-11"', 1)[0]
    assert 'fun weight()' in re.sub('<[^>]+>', '', method)


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        check(Path(sys.argv[1]).resolve(), Path(directory))
