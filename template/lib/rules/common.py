"""Shared settings and atomic generation of Ninja inputs (Python standard library)."""
import json
import os
from pathlib import Path
import shlex
import tempfile


def load(name):
    return json.loads(Path(name).read_text())


def arguments(argv):
    return ' '.join(shlex.quote(str(arg)).replace('$', '$$') for arg in argv)


def write(path, text):
    path = Path(path)
    if path.exists() and path.read_text() == text:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile('w', dir=path.parent, delete=False) as stream:
        stream.write(text)
    os.replace(stream.name, path)
    return True


def depfile(path, target, inputs):
    def escape(name):
        return str(name).replace('\\', '\\\\').replace(' ', '\\ ').replace('#', '\\#').replace('$', '$$')
    write(path, escape(target) + ': ' + ' '.join(escape(p) for p in sorted(set(map(str, inputs)))) + '\n')


def flags(text):
    # Historical -V accepts both shell arguments and CMake-style lists. Keep
    # quoted semicolons and quoting of an operand (e.g. an include directory).
    lexer = shlex.shlex(text, posix=True)
    lexer.whitespace += ';'
    lexer.whitespace_split = True
    lexer.commenters = ''
    return list(lexer)


def paths(items):
    """Literal paths on the input/output side of a Ninja build edge."""
    return ' '.join(str(p).replace('$', '$$').replace(' ', '$ ').replace(':', '$:') for p in items)
