# GPL-2.0-only. Fit a build_primitives.py shape to the native drawing.
#   python3 fit_primitives.py <workdir> <base> <rounds> <key> <sprite> <ground> <ax,az> [only=name,name]
# Builds <workdir>/<base>.json in Blender, measures it with compile-blender-obj
# at the game anchor, then nudges every coordinate of every part (coordinate
# descent, score = silhouette IoU + exact colours) and writes <base>-best.json.
import json, subprocess, sys, re, copy, os
from concurrent.futures import ThreadPoolExecutor
B = '/Applications/Blender.app/Contents/MacOS/Blender'
HERE = os.path.dirname(os.path.abspath(__file__))
work, base, rounds, key, sprite, ground, anchor = sys.argv[1:8]
only = set(sys.argv[8][5:].split(',')) if len(sys.argv) > 8 and sys.argv[8].startswith('only=') else None
empty = os.path.join(work, 'empty.blend')

def measure(name, p):
    j, blend, obj = (os.path.join(work, name + e) for e in ('.json', '.blend', '.obj'))
    json.dump(p, open(j, 'w'))
    for cmd in ([B, '-b', empty, '--python', f'{HERE}/build_primitives.py', '--', j, os.path.abspath(blend)],
                [B, '-b', blend, '--python', f'{HERE}/export_obj.py', '--', os.path.abspath(obj)]):
        if subprocess.run(cmd, capture_output=True).returncode: return (0, 0, 0)
    out = subprocess.run(['node', f'{HERE}/compile-blender-obj.mjs', obj, os.path.join(work, name), sprite, ground,
                          f'anchor={anchor}', f'key={key}'], capture_output=True, text=True).stdout
    m = re.search(r'silhouette_iou":([\d.]+),"exact_rgba_in_overlap":([\d.]+)', out)
    return (float(m[1]) + float(m[2]), float(m[1]), float(m[2])) if m else (0, 0, 0)

def knobs(p):
    for i, part in enumerate(p['parts']):
        if only and part['name'] not in only: continue
        for field in ('lo', 'hi', 'a', 'b'):
            for k in range(3):
                # Parts standing on the ground (y = 0) stay on it.
                if field in part and not (k == 1 and field in ('lo', 'a') and part[field][1] == 0): yield (i, field, k, .5)
        for field, step in (('r', .1), ('w', .05), ('ridge', .5)):
            if field in part: yield (i, field, None, step)

def nudge(p, knob, d):
    i, field, k, step = knob; q = copy.deepcopy(p)
    if k is None: q['parts'][i][field] = round(q['parts'][i][field] + d * step, 3)
    else: q['parts'][i][field][k] = round(q['parts'][i][field][k] + d * step, 3)
    return q

if __name__ == '__main__':
    P = json.load(open(os.path.join(work, base + '.json')))
    best = measure(base + '-s', P); print('start', best, flush=True); n = 0
    for r in range(int(rounds)):
        improved = False
        for knob in list(knobs(P)):
            cands = [nudge(P, knob, d) for d in (-1, 1)]
            names = [f'{base}-f{n + 1}', f'{base}-f{n + 2}']; n += 2
            with ThreadPoolExecutor(2) as ex: res = list(ex.map(lambda a: measure(*a), zip(names, cands)))
            k = max(range(2), key=lambda i: res[i][0])
            if res[k][0] > best[0] + 1e-4:
                best, P, improved = res[k], cands[k], True
                print(r, P['parts'][knob[0]]['name'], knob[1], knob[2], best, flush=True)
        json.dump(P, open(os.path.join(work, base + '-best.json'), 'w'))
        if not improved: break
    print('best', best)
