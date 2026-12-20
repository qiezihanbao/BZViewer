"""Interleave fresh launches, excluding warmup; V3 binary optional."""
import argparse, csv, ctypes, os, statistics, subprocess
from pathlib import Path
import bench


def run(exe, mode, image):
    env = dict(os.environ, FLUXENT_FORCE_WARP='0',
               BZ_DIRECT_GPU=str(int(mode == 'direct')), BZ_DISK_CACHE='0',
               BZ_TEST_ZOOM='0', BZ_TEST_DELAY='0', BZ_TEST_NO_ATTACH='0', BZ_TEST_NO_GPU='0')
    args = [exe, '--bench'] + ([image] if image else [])
    start = ctypes.c_longlong()
    ctypes.windll.kernel32.QueryPerformanceCounter(ctypes.byref(start))
    proc = subprocess.run(args, env=env, check=True, capture_output=True, timeout=30)
    show, submit, flush, ws, private, commit, peak, w, h, tw, th, frames, dpi, init = map(int, proc.stdout.split(b','))
    assert flush >= max(show, submit) > start.value and bool(w) == bool(image), proc.stdout
    def ms(t):
        return round(t*1000/bench.freq.value, 3)
    def stamp(t):
        return ms(t - start.value) if t else ''
    stats = dict(file=image.name if image else 'empty', mode=mode, show_ms=stamp(show),
                 submit_ms=stamp(submit), first_ms=stamp(flush), host_ms=ms(init),
                 private_mib=round(private/2**20, 3), peak_mib=round(peak/2**20, 3),
                 ws_mib=round(ws/2**20, 3), commit_mib=round(commit/2**20, 3),
                 dpi=dpi, width=w, height=h, texture_w=tw, texture_h=th, frames=frames)
    diag = list(map(int, proc.stderr.split(b',')))
    first, last, vendor, hr, begin, ready, transfer, present, switched, retired = diag
    if mode == 'v3':
        assert (first, last, hr) == (1, 0, 0) and vendor, diag
        assert flush <= begin <= ready <= transfer <= present <= switched <= retired, diag
    if mode in ('warp','demand'):
        assert first == last == 1 and not begin, diag
    if mode == 'direct':
        assert first == last == 0 and not begin, diag
    stats.update(first_warp=first, last_warp=last, vendor=vendor, hr=hr, begin_ms=stamp(begin),
                 ready_ms=stamp(ready), transfer_ms=stamp(transfer), present_ms=stamp(present),
                 switched_ms=stamp(switched), ui_ms=ms(retired-transfer) if retired else '')
    return stats


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('-n', type=int, default=5)
    parser.add_argument('--v3', type=Path)
    opts = parser.parse_args()
    modes = ['v3' if opts.v3 else 'direct', 'demand']
    with (bench.ROOT/'build/startup.csv').open('w', newline='') as f:
        writer = None
        for image in [None, *bench.sample_files()]:
            groups = {k: [] for k in modes}
            for i in range(opts.n+1):
                for mode in modes:
                    row = run(opts.v3 if mode == 'v3' else bench.exe, mode, image)
                    if writer is None:
                        writer = csv.DictWriter(f, ['run', *row]); writer.writeheader()
                    writer.writerow(dict(run=i, **row)); f.flush()
                    if i: groups[mode].append(row)
                modes = modes[1:]+modes[:1]
            for mode, rows in groups.items():
                keys = ['first_ms', 'host_ms', 'private_mib', 'peak_mib', 'ws_mib', 'commit_mib', 'switched_ms', 'ui_ms']
                print(rows[0]['file'], mode, {k:round(statistics.median(r[k] for r in rows), 2)
                      for k in keys if rows[0][k] != ''}, flush=True)
