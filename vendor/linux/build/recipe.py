"""LINUX.BIN (/SDOS/TERM/TOOLS/LINUX.BIN, x86_64): runs unchanged Linux programs. Made
from src/ here and the system calls of the SDOS C library (vendor/musl/build/sdos/posix.c)."""
import importlib.util
from pathlib import Path

ROOT = Path('vendor/linux')


def musl():
    spec = importlib.util.spec_from_file_location('sdos_musl', 'vendor/musl/build/recipe.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def prepare(b):
    library = musl()
    sysroot = library.sysroot(b)
    script = ROOT / 'build/build.sh'
    output = Path('build/vendor/linux/x86_64/LINUX.BIN')
    gui = Path('src/files/SDOS/GUI/CORE/GUI.BIN')
    inputs = [*library.files(ROOT, skip=('licenses',)), *library.tools(), library.SDOS / 'posix.c', library.SDOS / 'filecache.h', sysroot,
              *sorted(gui.glob('*.h')), *sorted(Path('src/files/SDOS/LIBS/KERNEL.LIB').glob('*.h')), Path('src/files/SDOS/LIBS/NET/TCP.LIB/transport.h')]
    b.cached_command(output, inputs, ['sh', str(script), str(sysroot), str(output)], 'Building LINUX.BIN')
    return [], [str(output)]
