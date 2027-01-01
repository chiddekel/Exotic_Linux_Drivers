#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Results and verdict from vs3d-bench reports.

    tools/report.py report.json [more.json ...]
    tools/report.py --self-test

The rules were fixed before any measurement on a real card (docs/measuring.md, "Decision rule").
"""
import json
import random
import statistics
import sys

NEEDED = ("note box config versus switches scene scene_hash run commit kernel module chip_rev "
          "exploratory not_run load fps_limit frames elapsed_ms frame_median_ms frame_p95_ms "
          "latency_ms work_per_s upload_bytes cmd_bytes late_copies blocked").split()
SAME = "box scene_hash commit kernel module chip_rev frames".split()
MIN_RUNS = 10
GAIN = 5.0      # percent


class BadReport(Exception):
    pass


def load(paths):
    rows = []
    for path in paths:
        with open(path) as f:
            for number, line in enumerate(f, 1):
                if not line.strip():
                    continue
                try:
                    row = json.loads(line)
                except ValueError as e:
                    raise BadReport(f"{path}:{number}: not JSON: {e}")
                for field in NEEDED:
                    if field not in row:
                        raise BadReport(f"{path}:{number}: field \"{field}\" is missing")
                rows.append(row)
    return rows


def gain_percent(base, new, higher_is_better):
    b, n = statistics.median(base), statistics.median(new)
    if not b:
        return 0.0
    return 100 * (n / b - 1) if higher_is_better else 100 * (1 - n / b)


def compare(base, new, higher_is_better=False, rounds=10000):
    """Median gain in percent and its 95% bootstrap interval."""
    rng = random.Random(1)
    values = sorted(gain_percent(rng.choices(base, k=len(base)), rng.choices(new, k=len(new)),
                                 higher_is_better) for _ in range(rounds))
    return (gain_percent(base, new, higher_is_better),
            values[int(rounds * 0.025)], values[int(rounds * 0.975) - 1])


def name_of(result):
    median, low, high = result
    if low <= 0 <= high:
        return "inconclusive"
    if high < 0:
        return "slower"
    return "gain" if median >= GAIN else "small gain"


def verdict(against_cache, against_base):
    if name_of(against_cache) == "gain" and name_of(against_base) == "gain":
        return "confirmed"
    if against_cache[2] < GAIN:
        return "rejected"
    return "inconclusive"


def report(rows, out=print):
    usable = [r for r in rows if not r["exploratory"] and not r["not_run"]]
    for r in rows:
        if r["not_run"]:
            out(f"not run: {r['config']} {r['scene']} run {r['run']}: the fallback timer, not the "
                "interrupt, completed most frames")
    if len(rows) - len(usable):
        out(f"{len(rows) - len(usable)} exploratory or not-run rows are left out")
    if not usable:
        out("no usable rows")
        return None
    emulated = any(r["note"] for r in usable)
    if emulated:
        out("NOT PERFORMANCE EVIDENCE: these runs come from an emulator.")
    answers = {}
    for scene, load in sorted({(r["scene"], r["load"]) for r in usable}):
        group = [r for r in usable if (r["scene"], r["load"]) == (scene, load)]
        for field in SAME + ["fps_limit"]:
            seen = {str(r[field]) for r in group}
            if len(seen) > 1:
                raise BadReport(f"scene {scene}: rows differ in \"{field}\": {', '.join(sorted(seen))}")
        metric = "work_per_s" if load else "elapsed_ms"
        runs, info = {}, {}
        for r in group:
            if (r["config"], r["run"]) in info:
                raise BadReport(f"scene {scene}: {r['config']} run {r['run']} is there twice")
            info[r["config"], r["run"]] = info[r["config"]] = r
            runs.setdefault(r["config"], []).append(r[metric])
        out(f"\nscene {scene} ({group[0]['scene_hash']}), {group[0]['box']}, "
            + (f"background work at {group[0]['fps_limit']:g} frames per second" if load
               else "elapsed time"))
        out(f"{'config':7}{'runs':>5}{metric:>12}{'p95 ms':>9}{'latency':>9}{'KB up':>7}  "
            "compared with: median gain [95% interval]")
        for config, values in runs.items():
            mine = [r for r in group if r["config"] == config]
            line = (f"{config:7}{len(values):5}{statistics.median(values):12.1f}"
                    f"{statistics.median(r['frame_p95_ms'] for r in mine):9.2f}"
                    f"{statistics.median(r['latency_ms'] for r in mine):9.2f}"
                    f"{mine[0]['upload_bytes'] / 1024:7.0f}")
            versus = info[config]["versus"]
            if versus in runs:
                result = compare(runs[versus], values, bool(load))
                line += (f"  {versus}: {result[0]:+.1f}% [{result[1]:+.1f}, {result[2]:+.1f}] "
                         + name_of(result))
                if min(len(values), len(runs[versus])) < MIN_RUNS:
                    line += f" (fewer than {MIN_RUNS} runs)"
            out(line)
        if load or not all(c in runs for c in ("BASE", "+3", "ALL")):
            continue
        if emulated or min(len(runs[c]) for c in ("BASE", "+3", "ALL")) < MIN_RUNS:
            answers[scene] = "no verdict"
            out("hypothesis: no verdict, "
                + ("it needs a real card" if emulated else f"it needs {MIN_RUNS} runs"))
        else:
            answers[scene] = verdict(compare(runs["+3"], runs["ALL"]),
                                     compare(runs["BASE"], runs["ALL"]))
            out(f"hypothesis: {answers[scene]} for scene {scene}")
    return answers


def self_test():
    def rows(note="", runs=10, **medians):
        rng = random.Random(2)
        out = []
        for config, ms in medians.items():
            config = {"P3": "+3"}.get(config, config)
            for run in range(1, runs + 1):
                row = dict.fromkeys(NEEDED, 0)
                row.update(note=note, box="x", config=config, scene="medium", run=run,
                           versus={"BASE": "", "+3": "BASE", "ALL": "+3"}[config],
                           elapsed_ms=ms * rng.uniform(0.99, 1.01))
                out.append(row)
        return out

    def quiet(_):
        pass

    def fails(data, text):
        try:
            report(data, quiet)
        except BadReport as e:
            return text in str(e)
        return False

    checks = [
        report(rows(BASE=100, P3=90, ALL=70), quiet) == {"medium": "confirmed"},
        report(rows(BASE=100, P3=90, ALL=89), quiet) == {"medium": "rejected"},
        report(rows(BASE=100, P3=90, ALL=99), quiet) == {"medium": "rejected"},
        # ALL gains against the cache alone, but not against BASE
        report(rows(BASE=70, P3=90, ALL=70), quiet) == {"medium": "inconclusive"},
        report(rows(BASE=100, P3=90, ALL=70, note="not performance evidence"), quiet)
        == {"medium": "no verdict"},
        report(rows(BASE=100, P3=90, ALL=70, runs=9), quiet) == {"medium": "no verdict"},
        name_of((6, 1, 9)) == "gain", name_of((3, 1, 5)) == "small gain",
        name_of((-3, -5, -1)) == "slower", name_of((3, -1, 6)) == "inconclusive",
        verdict((6, -1, 9), (20, 18, 22)) == "inconclusive",
        compare([100] * 10, [120] * 10, True)[0] > 19,
        fails(rows(BASE=100) + rows(BASE=100), "twice"),
        fails(rows(BASE=100) + [dict(rows(ALL=1)[0], scene_hash="other")], "scene_hash"),
    ]
    bad = [i for i, ok in enumerate(checks) if not ok]
    print(f"report.py: {len(checks) - len(bad)} of {len(checks)} checks passed"
          + (f", failed: {bad}" if bad else ""))
    return 1 if bad else 0


def main():
    args = sys.argv[1:]
    if args == ["--self-test"]:
        return self_test()
    if not args or args[0].startswith("-"):
        print(__doc__.strip(), file=sys.stderr)
        return 2
    try:
        report(load(args))
    except (BadReport, OSError) as e:
        print(f"report.py: {e}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
