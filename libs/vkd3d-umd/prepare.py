#!/usr/bin/env python3
# SPDX-License-Identifier: LGPL-2.1-or-later
"""Export the tracked tree and apply the WDDM changes outside the checkout."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def git(root, *args):
    return subprocess.check_output(['git', *args], cwd=root)


def export(root, dest):
    for record in git(root, 'ls-files', '--stage', '-z').split(b'\0'):
        if not record:
            continue
        meta, name = record.split(b'\t', 1)
        mode, sha, stage = meta.split()
        source, target = root / os.fsdecode(name), dest / os.fsdecode(name)
        if stage != b'0':
            raise SystemExit(f'Unmerged path {source}')
        if mode == b'160000':
            if not (source / '.git').exists() or git(source, 'rev-parse', 'HEAD').strip() != sha:
                raise SystemExit(f'Initialize the pinned submodule at {source}')
            export(source, target)
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target, follow_symlinks=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path, help='New source directory for the UMD build')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[2]
    dest = args.destination.absolute()
    if dest.exists() or dest.is_symlink():
        parser.error('Destination already exists')
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        tree = Path(tmp) / 'src'
        export(root, tree)
        dxil = tree / 'subprojects/dxil-spirv'
        for cwd, name in [(tree, 'wddm'), (dxil, 'dxil-spirv'),
                          (dxil / 'subprojects/dxbc-spirv', 'dxbc-spirv')]:
            patch = tree / 'libs/vkd3d-umd/patches' / (name + '.patch')
            env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(cwd.parent))
            subprocess.run(['git', 'apply', '--whitespace=error', str(patch)],
                           cwd=cwd, env=env, check=True)
        tree.rename(dest)


if __name__ == '__main__':
    main()
