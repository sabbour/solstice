"""Run the blank-to-sound gate; audio and reports stay outside Git."""
import argparse
import json
import os
import time

import numpy as np

import exp_search as search
import lab
import objectives as ob
import targets


def development(renderer, count):
    known = search.test_set(0)
    rng = np.random.default_rng(777)
    out = []
    cache = os.path.join(lab.LAB, "development.json")
    if os.path.exists(cache):
        with open(cache) as f:
            saved = json.load(f)
        if len(saved) >= count - len(known):
            return known + [tuple(row) for row in saved[:count - len(known)]]
    for i in range(count - len(known)):
        while True:
            theta = targets.random_theta(rng)
            notes = targets.random_notes(rng)
            if len(notes) == 1:
                notes.append([notes[0][0] + 7, 1.6, 2.2])
            if len({n[0] for n in notes}) == 1:
                notes[1] = [notes[1][0] + 7, notes[1][1], notes[1][2]]
            held = search.held_notes(notes)
            clean = lab.render_theta(renderer, theta, held, targets.FRAMES)
            blank = renderer.render([], search.analysis_notes(held, theta), targets.FRAMES)
            b = ob.auditory_distance(clean, blank)
            if np.max(np.abs(clean)) > 1e-4 and b >= 0.10:
                out.append(("random%d" % i, theta, notes, lab.CONT_NAMES))
                with open(cache, "w") as f:
                    json.dump(out, f)
                print("development", i + 1, "gap", round(b, 3), flush=True)
                break
    return known + out


def run(args):
    os.makedirs(lab.LAB, exist_ok=True)
    path = args.output or os.path.join(lab.LAB, "baseline.jsonl")
    done = {}
    if os.path.exists(path):
        with open(path) as f:
            for line in f:
                row = json.loads(line)
                done[(row["target"], row["seed"], row["budget"])] = row
    renderer = lab.Renderer(workers=args.workers)
    try:
        if args.targets:
            chosen = [v for v in search.test_set(0) if v[0] in args.targets.split(",")]
        else:
            chosen = development(renderer, 40)
            if args.random_only:
                chosen = [v for v in chosen if v[0].startswith("random")]
        for name, truth, notes, active in chosen:
            if os.path.exists(path):
                with open(path) as f:
                    for line in f:
                        row = json.loads(line)
                        done[(row["target"], row["seed"], row["budget"])] = row
            names = {key[0] for key in done}
            misses = 0
            for target in names:
                values = [done[(target, seed, args.long_budget)]["gap"]
                          for seed in range(args.seeds)
                          if (target, seed, args.long_budget) in done]
                short = [done[(target, seed, args.budget)]["gap"]
                         for seed in range(args.seeds)
                         if (target, seed, args.budget) in done]
                if len(values) >= 3 and sum(v < 0.8 for v in values) >= 3:
                    misses += 1
                elif len(short) == args.seeds and len(values) == 0 and np.median(short) < 0.8:
                    pass
            if misses >= 9:
                print("gate failed: at least 9 targets missed at 5000 renders", flush=True)
                return
            fit_notes = search.analysis_notes(notes, truth)
            held = search.analysis_notes(search.held_notes(notes), truth)
            clean = lab.render_theta(renderer, truth, notes, targets.FRAMES)
            reference = lab.render_theta(renderer, truth, search.held_notes(notes), targets.FRAMES)
            exact = lab.render_theta(renderer, truth, search.held_notes(notes), targets.FRAMES)
            blank = renderer.render([], held, targets.FRAMES)
            b = ob.auditory_distance(reference, blank)
            f = ob.auditory_distance(reference, exact)
            for seed in range(args.seeds):
                key = (name, seed, args.budget)
                if key not in done:
                    started = time.monotonic()
                    theta, used = search.run("explore+coord", renderer, clean, fit_notes, ob.fit_loss,
                                             args.budget, None, seed)
                    audio = lab.render_theta(renderer, theta, held, targets.FRAMES)
                    gap = search.gap(reference, exact, audio, blank)
                    row = dict(target=name, seed=seed, budget=args.budget, gap=gap, blank=b,
                               exact=f, distance=ob.auditory_distance(reference, audio),
                               seconds=time.monotonic() - started, renders=used, theta=theta)
                    with open(path, "a") as f:
                        f.write(json.dumps(row) + "\n")
                    done[key] = row
                    print(json.dumps(row), flush=True)
            med = np.median([done[(name, seed, args.budget)]["gap"] for seed in range(args.seeds)])
            if med >= 0.8 or not args.long_budget:
                continue
            for seed in range(args.seeds):
                key = (name, seed, args.long_budget)
                if key in done:
                    continue
                prior = [done[(name, i, args.long_budget)]["gap"] for i in range(args.seeds)
                         if (name, i, args.long_budget) in done]
                if sum(v < 0.8 for v in prior) >= 3:
                    break
                started = time.monotonic()
                theta, used = search.run("explore+coord", renderer, clean, fit_notes, ob.fit_loss,
                                         args.long_budget, None, seed)
                audio = lab.render_theta(renderer, theta, held, targets.FRAMES)
                row = dict(target=name, seed=seed, budget=args.long_budget,
                           gap=search.gap(reference, exact, audio, blank), blank=b, exact=f,
                           distance=ob.auditory_distance(reference, audio),
                           seconds=time.monotonic() - started, renders=used, theta=theta)
                with open(path, "a") as f:
                    f.write(json.dumps(row) + "\n")
                done[key] = row
                print(json.dumps(row), flush=True)
    finally:
        renderer.close()
    for budget in (args.budget, args.long_budget):
        if not budget:
            continue
        rows = [r for (name, seed, b), r in done.items() if b == budget]
        names = sorted({r["target"] for r in rows})
        medians = [np.median([r["gap"] for r in rows if r["target"] == name]) for name in names]
        print("budget", budget, "passes", sum(v >= 0.8 for v in medians), "/", len(names),
              "median gaps", sorted(round(v, 3) for v in medians), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--budget", type=int, default=200)
    parser.add_argument("--long-budget", type=int, default=5000)
    parser.add_argument("--seeds", type=int, default=5)
    parser.add_argument("--workers", type=int, default=int(os.environ.get("PRISM_WORKERS", "8")))
    parser.add_argument("--targets")
    parser.add_argument("--random-only", action="store_true")
    parser.add_argument("--output")
    run(parser.parse_args())
