"""Run a converter's independent pieces (one car, one picture) in several processes at once.

    par.run(fn, [args, ...])   fn(*args) for each, in worker processes; returns the results in order

fn must be a module-level function (the workers import its module). SUPER3DX_POOL sets how many workers (1: none, all in this process); by default
half the processor's threads, as the setup also runs several converters side by side (tools/pipeline.py run_steps)."""
import os
import sys


def workers():
    v = os.environ.get("SUPER3DX_POOL", "")
    if v.isdigit():
        return max(1, int(v))
    if "ANDROID_ROOT" in os.environ:  # (Android kills an app past 32 processes: up to three steps at once, two workers each)
        return 2
    return max(1, (os.cpu_count() or 2) // 2)


def run(fn, jobs):
    jobs = [tuple(j) for j in jobs]
    n = min(workers(), len(jobs))
    if n <= 1:
        return [fn(*j) for j in jobs]
    import concurrent.futures
    with concurrent.futures.ProcessPoolExecutor(max_workers=n) as ex:
        futs = [ex.submit(fn, *j) for j in jobs]
        out = []
        for f in futs:
            out.append(f.result())
            sys.stdout.flush()
        return out
