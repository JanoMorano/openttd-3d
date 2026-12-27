#!/usr/bin/env python3
"""Runs the in-game 3D tests: the test program inside a private copy of a packaged Mac game.

Usage: tools/world3d/run-native-tests.py --app <package.app> [--only text] [--jobs 3] [--catalog <catalog.pack>] [--list]

The tests and what they need are in native-tests.json. Results, pictures and logs go to
build/v2/test-output/native/<time>. A test that needs the keyboard focus runs alone, so
leave the mouse and the keyboard alone while it runs. The copy of the game is removed at the end.
"""
import argparse, ctypes, hashlib, json, os, shutil, signal, subprocess, sys, threading, time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SAVES = ROOT / 'tests/data/world3d/saves'
MEMORY_LIMIT = 4 * 1024**3
BUNDLE = 'org.openttd.world3d.nativetest'


class Usage(ctypes.Structure):
    _fields_ = [('uuid', ctypes.c_uint8 * 16)] + [(n, ctypes.c_uint64) for n in
                ('user', 'system', 'pkg', 'irq', 'pageins', 'wired', 'rss', 'footprint', 'start', 'exit')]


def stage(product, binary, target, catalog):
    """Signed private copy of a checked package with the test program inside."""
    subprocess.run(['node', 'tools/world3d/package-v2-app.mjs', '--check', str(product)], cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['cp', '-Rc', str(product), str(target)], check=True)
    shutil.copy2(binary, target / 'Contents/MacOS/openttd')
    if catalog:
        shutil.copy2(catalog, target / 'Contents/Resources/World3D/catalog.pack')
    # Its own identity: a crash of a test must neither touch the real game nor bring up the system's question about reopening windows.
    subprocess.run(['plutil', '-replace', 'CFBundleIdentifier', '-string', BUNDLE, str(target / 'Contents/Info.plist')], check=True)
    subprocess.run(['defaults', 'write', BUNDLE, 'ApplePersistenceIgnoreState', '-bool', 'YES'], check=True)
    subprocess.run(['codesign', '--force', '--deep', '--sign', '-', str(target)], check=True, stderr=subprocess.DEVNULL)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(target)], check=True)


def run(case, exe, out):
    folder = out / case['id']
    (folder / 'tmp').mkdir(parents=True)
    env = {**os.environ, 'TMPDIR': str(folder / 'tmp'), 'OPENTTD_V2_VISUAL_CAPTURE': '1',
           'WORLD3D_INSPECTION_SAVE': str(SAVES / f"inspection-{case.get('map', 64)}.sav"),
           'WORLD3D_INSPECTION_BINARY_DIR': str(exe.parent.parent / 'Resources'), **case.get('env', {})}
    lib = ctypes.CDLL('/usr/lib/libproc.dylib')
    start, peak, reason = time.monotonic(), 0, None
    with (folder / 'process.log').open('w') as log:
        child = subprocess.Popen([str(exe), case['test']], env=env, stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
        while child.poll() is None:
            usage = Usage()
            if lib.proc_pid_rusage(child.pid, 0, ctypes.byref(usage)) == 0:
                peak = max(peak, usage.footprint)
            if time.monotonic() - start > case.get('seconds', 90):
                reason = 'time limit'
            elif peak > MEMORY_LIMIT:
                reason = 'memory limit'
            if reason:
                os.killpg(child.pid, signal.SIGTERM)
                try:
                    child.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.killpg(child.pid, signal.SIGKILL)
                    child.wait()
            time.sleep(.2)
    text = (folder / 'process.log').read_text(errors='replace')
    # A name that matches nothing also ends with success, so ask for the test program's own summary.
    passed = child.returncode == 0 and not reason and 'All tests passed (' in text
    why = reason
    if not passed and not why and 'due to a fatal error condition' in text:
        why = 'the game crashed: ' + text.split('due to a fatal error condition:')[1].strip().splitlines()[0]
    if not passed and not why:
        lines = text.splitlines()
        at = next((i for i, line in enumerate(lines) if 'with message' in line), None)
        why = ' '.join(line.strip() for line in lines[at + 1:at + 5] if line.strip() and '====' not in line) if at is not None else (lines[-1] if lines else 'no output')
    return {'id': case['id'], 'test': case['test'], 'result': 'pass' if passed else 'fail', 'exit': child.returncode,
            'seconds': round(time.monotonic() - start, 1), 'memory_mib': peak >> 20, 'reason': None if passed else why}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--app', type=Path)
    parser.add_argument('--binary', type=Path, default=ROOT / 'build/w03-gate-on-release/openttd_test')
    parser.add_argument('--catalog', type=Path, help='try another catalog.pack than the one in the package')
    parser.add_argument('--cases', type=Path, default=Path(__file__).with_name('native-tests.json'))
    parser.add_argument('--only', default='', help='run only tests whose id or name holds this text')
    parser.add_argument('--jobs', type=int, default=3, help='how many games run at once; each needs up to 3 GB of memory')
    parser.add_argument('--env', action='append', default=[], metavar='NAME=VALUE', help='give every test this variable as well')
    parser.add_argument('--list', action='store_true')
    args = parser.parse_args()
    cases = [c for c in json.loads(args.cases.read_text())['tests'] if args.only in c['id'] or args.only in c['test']]
    for case in cases:
        case['env'] = {**case.get('env', {}), **dict(e.split('=', 1) for e in args.env)}
    if args.list or not cases:
        print('\n'.join(f"{c['id']:28}{c['test']}" for c in cases) or 'No such test.')
        return 0 if cases else 2
    if not args.app:
        parser.error('--app is missing')
    known = set(subprocess.run([str(args.binary), '--list-test-names-only', '[.world3d-native]'], capture_output=True, text=True).stdout.splitlines())
    unknown = [c['test'] for c in cases if c['test'] not in known]
    if unknown:
        sys.exit('The test program does not have: ' + '; '.join(unknown))
    out = ROOT / 'build/v2/test-output/native' / (time.strftime('%Y%m%d-%H%M%S-') + str(os.getpid()))
    out.mkdir(parents=True)
    app = out / 'Test.app'
    stage(args.app.resolve(), args.binary, app, args.catalog)
    exe, results, lock = app / 'Contents/MacOS/openttd', [], threading.Lock()

    def one(case):
        result = run(case, exe, out)
        with lock:
            results.append(result)
            print(f"{result['result'].upper():5}{result['id']:28}{result['seconds']:6} s {result['memory_mib']:5} MiB  {(result['reason'] or '')[:200]}", flush=True)

    try:
        with ThreadPoolExecutor(max(1, args.jobs)) as pool:
            list(pool.map(one, [c for c in cases if not c.get('focus')]))
        for case in cases:
            if case.get('focus'):
                one(case)
    finally:
        shutil.rmtree(app)
        subprocess.run(['defaults', 'delete', BUNDLE], stderr=subprocess.DEVNULL)
    failed = [r['id'] for r in results if r['result'] != 'pass']
    (out / 'results.json').write_text(json.dumps({'binary_sha256': hashlib.sha256(args.binary.read_bytes()).hexdigest(), 'app': str(args.app), 'catalog': str(args.catalog or 'of the package'), 'results': results}, indent=1) + '\n')
    print(f"{len(results) - len(failed)} of {len(results)} passed; {out.relative_to(ROOT)}")
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
