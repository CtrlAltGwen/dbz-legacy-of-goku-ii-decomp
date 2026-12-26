"""Generate an editable ALFP project from a cartridge and local sources."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DIGEST = 'a51382a23fbfba425074fc75821ac653b56134648c31ef80a26181e256a54925'
STEPS = 'maps sprites music texts images code'.split()
TABLES = 'names placement constants'.split()


def prepare(project):
    template = ROOT / 'tools/project'
    shutil.copytree(ROOT / 'src', project / 'src')
    (project / 'tools').mkdir()
    for item in template.iterdir():
        if item.suffix in {'.py', '.c'}:
            shutil.copyfile(item, project / 'tools' / item.name)
    shutil.copyfile(template / 'Makefile', project / 'Makefile')
    (project / 'data/code').mkdir(parents=True)
    (project / 'assets').mkdir()
    for name in TABLES:
        shutil.copyfile(template / f'{name}.csv', project / f'data/code/{name}.csv')


def extract(project, step):
    result = subprocess.run([sys.executable, '-B', f'tools/{step}.py'], cwd=project,
                            capture_output=True, text=True)
    if result.returncode:
        raise SystemExit(f'Extracting {step} failed.\n{result.stdout}{result.stderr}')
    print(f'Extracted {step}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rom', type=Path)
    parser.add_argument('--out', type=Path, default=ROOT / 'editable')
    args = parser.parse_args()
    if args.out.exists() or args.out.is_symlink():
        parser.error('Output already exists. Choose a new directory with --out.')
    cart = args.rom.read_bytes()
    if hashlib.sha256(cart).hexdigest() != DIGEST:
        parser.error('Expected the European ALFP revision 0 ROM.')
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.out.parent, prefix='.extract-') as tmp:
        project = Path(tmp) / 'project'
        prepare(project)
        reference = project / 'reference'
        reference.mkdir()
        (reference / 'eu.gba').write_bytes(cart)
        with ThreadPoolExecutor() as pool:
            list(pool.map(lambda step: extract(project, step), STEPS))
        shutil.rmtree(reference)
        subprocess.run(['make', '-s', 'compile'], cwd=project, check=True)
        project.rename(args.out)
    print(args.out / 'build/rom.gba')


if __name__ == '__main__':
    main()
