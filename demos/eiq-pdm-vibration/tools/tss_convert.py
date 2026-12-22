#!/usr/bin/env python3
"""Convert eiq-pdm-vibration capture logs into eIQ Time Series Studio files.

The capture firmware prints one line per sample:

    VIB,<t_ms>,<state>,<ax_g>,<ay_g>,<az_g>

The connected firmware classifies one window of samples at a time, from three
numbers that describe the vibration in that window:

    level         how strong the vibration is: the RMS over all three axes,
                  in g, capped at LEVEL_CAP_G
    kurtosis      how spiky it is: about 1.5 for a smooth sine, 3 for noise,
                  higher for short bursts
    median_ratio  how continuous it is: the median of the absolute readings
                  divided by their RMS; about 1 for a smooth sine, 0.7 for
                  noise, near 0 when the vibration comes in short bursts

All three are measured about the mean of the window, which removes gravity,
so they do not depend on the angle the board rests at. The kurtosis and the
median ratio are worked out per axis and averaged with each axis weighted by
its vibration energy, so an axis that is barely moving does not count. Neither
of them changes when the vibration gets stronger or weaker, and the level is
capped: above the cap the motors are plainly running, and how hard the board
shakes beyond that differs from board to board and rises as the motors warm
up, so it is kept away from the model.

This tool builds the training data the same way. Every run of one motor state
is cut into 1 s windows (overlapping, so one capture yields many rows), and
each window becomes one row:

    level kurtosis median_ratio

eIQ Time Series Studio import wants SPACE-delimited files of numeric channels
only, ONE FILE PER CLASS, so the rows are written to <outdir>/<state>.csv.

Usage:  python tss_convert.py <capture.log> [<capture2.log> ...] [outdir]

Several logs (for example, captures from different boards or resting
positions) are merged into one set of per-class files. The last argument is
taken as the output folder when it is not an existing file; the default is a
"tss" folder next to the first log.
"""
import collections
import math
import os
import sys

WINDOW_MS = 1000          # must match WINDOW_MS in src/main.c
LEVEL_CAP_G = 0.2         # must match LEVEL_CAP_G in src/main.c
HOP_MS = 200              # step between overlapping training windows
SETTLE_MS = 300           # skipped after a state change while the motors settle
MIN_WINDOW_SAMPLES = 40   # a sparser window is not a usable vibration estimate
RUN_GAP_MS = 500          # a longer gap (or time going backwards) starts a new run
VAR_FLOOR = 1e-12         # below this variance (g^2) an axis counts as not moving

COLUMNS = ("level", "kurtosis", "median_ratio")


def parse(src):
    """Yield (t_ms, state, (ax, ay, az)) for every complete data line."""
    with open(src) as f:
        for line in f:
            line = line.strip()
            if not line.startswith("VIB,"):
                continue                    # skip banners / "# state ->" comments
            p = line.split(",")
            if len(p) < 6:
                continue                    # truncated line
            try:
                yield int(p[1]), p[2], (float(p[3]), float(p[4]), float(p[5]))
            except ValueError:
                continue                    # the CSV header line


def runs(samples):
    """Group samples into (state, [(t_ms, (ax, ay, az)), ...]) runs of one state."""
    state, run, last_t = None, [], 0
    for t, st, g in samples:
        if st != state or not 0 <= t - last_t < RUN_GAP_MS:
            if run:
                yield state, run
            state, run = st, []
        run.append((t, g))
        last_t = t
    if run:
        yield state, run


def median(values):
    """Median of a list; the mean of the two middle values when it is even."""
    v = sorted(values)
    mid = len(v) // 2
    return v[mid] if len(v) % 2 else (v[mid - 1] + v[mid]) / 2


def window_features(win):
    """(level, kurtosis, median_ratio) of [(ax, ay, az), ...].

    The same arithmetic as vib_window() in src/main.c. Per axis, about the
    mean of the window: m2 and m4 are the 2nd and 4th moments and med is the
    median absolute deviation. The axes are then combined, weighted by m2.
    """
    n = len(win)
    energy = spiky = steady = 0.0
    for i in range(3):
        mean = sum(g[i] for g in win) / n
        dev = [g[i] - mean for g in win]
        m2 = sum(d * d for d in dev) / n
        if m2 <= VAR_FLOOR:
            continue                        # this axis is not moving
        m4 = sum(d ** 4 for d in dev) / n
        energy += m2
        spiky += m4 / m2                    # m2 * kurtosis
        steady += math.sqrt(m2) * median(abs(d) for d in dev)   # m2 * med / rms
    if energy <= VAR_FLOOR:
        return 0.0, 0.0, 0.0
    return min(math.sqrt(energy), LEVEL_CAP_G), spiky / energy, steady / energy


def run_windows(run, hop_ms=HOP_MS, settle_ms=SETTLE_MS):
    """Yield the sample lists of the complete WINDOW_MS windows inside one run."""
    t_end = run[-1][0]
    start = run[0][0] + settle_ms
    lo = 0
    while start + WINDOW_MS <= t_end:
        while run[lo][0] < start:
            lo += 1
        hi = lo
        while hi < len(run) and run[hi][0] < start + WINDOW_MS:
            hi += 1
        if hi - lo >= MIN_WINDOW_SAMPLES:
            yield [g for _, g in run[lo:hi]]
        start += hop_ms


def convert(sources):
    """Return {state: [window_features(), ...]} for all the logs together."""
    by_state = collections.defaultdict(list)
    for src in sources:
        for state, run in runs(parse(src)):
            by_state[state].extend(window_features(w) for w in run_windows(run))
    return by_state


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        sys.exit(1)
    outdir = None
    if len(args) > 1 and not os.path.isfile(args[-1]):
        outdir = args.pop()
    if outdir is None:
        outdir = os.path.join(os.path.dirname(os.path.abspath(args[0])), "tss")
    os.makedirs(outdir, exist_ok=True)

    by_state = convert(args)
    if not any(by_state.values()):
        print("No complete 'VIB,...' windows found in", ", ".join(args))
        sys.exit(2)

    for state, rows in sorted(by_state.items()):
        path = os.path.join(outdir, f"{state}.csv")
        with open(path, "w", newline="") as o:
            for level, kurt, ratio in rows:
                o.write(f"{level:.5f} {kurt:.3f} {ratio:.3f}\n")
        med = [median(r[i] for r in rows) for i in range(len(COLUMNS))]
        print(f"  {state:<11} {len(rows):>5} windows, median level {med[0]:.3f} g, "
              f"kurtosis {med[1]:.1f}, median ratio {med[2]:.2f} -> {path}")
    print(f"Done. In TSS: import each file, delimiter = Space, channels = "
          f"{len(COLUMNS)} ({', '.join(COLUMNS)}), and set the class per file "
          "(balanced = healthy, unbalanced = fault).")


if __name__ == "__main__":
    main()
