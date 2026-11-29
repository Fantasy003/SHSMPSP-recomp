"""Launch project scripts with Python or the packaged builder's interpreter."""

from pathlib import Path
import sys


def python_command(script, *arguments):
    prefix = [sys.executable]
    if getattr(sys, 'frozen', False):
        prefix.append('--python-script')
    return [*prefix, str(Path(script)), *map(str, arguments)]
