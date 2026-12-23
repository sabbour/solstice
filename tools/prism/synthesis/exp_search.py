"""Experiment 3: which search finds the known answer with a fixed render budget?

Each method starts from the blank init MPE base. Every method reports the
best candidate by the search objective. The report gives the PRISM 0-100
score, the log-mel loss, and the parameter error against the known answer.
"""
import json
import os
import sys
import time
import numpy as np

sys.path.insert(0, os.path.dirname(__file__))
import lab  # noqa: E402
import objectives as ob  # noqa: E402
import targets  # noqa: E402

NAMES = lab.CONT_NAMES
LO = np.array([c[1] for c in lab.CONT])
HI = np.array([c[2] for c in lab.CONT])


def to_theta(x, disc):
    t = lab.default_theta()
    t.update(disc)
    for n, v, lo, hi in zip(NAMES, np.clip(x, 0, 1), LO, HI):
        t[n] = float(lo + v * (hi - lo))
    return t


def from_theta(t):
    return np.array([(t[n] - lo) / (hi - lo) for n, lo, hi in zip(NAMES, LO, HI)]), \
        {k: t[k] for k in lab.DISC}


class Search:
    def __init__(self, renderer, ref, notes, objective, budget):
        self.r, self.ref, self.notes = renderer, ref, notes
        self.obj = objective
        self.budget = budget
        self.used = 0
        self.best = (np.inf, None)

    def evaluate(self, thetas):
        thetas = thetas[: max(0, self.budget - self.used)]
        if not thetas:
            return []
        audio = self.r.render_many([(lab.ops_from(t), self.notes, len(self.ref)) for t in thetas])
        self.used += len(thetas)
        losses = []
        for t, a in zip(thetas, audio):
            loss = self.obj(self.ref, a, self.notes)
            losses.append(loss)
            if loss < self.best[0]:
                self.best = (loss, t)
        return losses

    def left(self):
        return self.budget - self.used


def structure_scan(s, x, disc):
    """Tries each discrete choice once, in a fixed order, keeping the best."""
    for name in ("wave", "filter", "unison", "lfo", "octave"):
        options = [c for c in lab.DISC[name] if c != disc[name]]
        cands = [dict(disc, **{name: c}) for c in options]
        losses = s.evaluate([to_theta(x, d) for d in [disc] + cands])
        if not losses:
            break
        disc = ([disc] + cands)[int(np.argmin(losses))]
    return disc


def coord(s, x, disc, steps=(0.2, 0.1, 0.05)):
    best = s.evaluate([to_theta(x, disc)])
    best = best[0] if best else np.inf
    for step in steps:
        improved = True
        while improved and s.left() > 0:
            improved = False
            for i in range(len(x)):
                name = NAMES[i]
                if (name == "detune" and disc["unison"] == 1
                    or name in ("cutoff", "resonance", "fenv") and disc["filter"] == "off"
                    or name == "fdecay" and x[NAMES.index("fenv")] == 0.5
                    or name in ("lforate", "lfodepth") and disc["lfo"] == "none"
                    or name == "delaytime" and x[NAMES.index("delay")] == 0
                    or name == "reverbsize" and x[NAMES.index("reverb")] == 0):
                    continue
                cands = []
                for sign in (1, -1):
                    y = x.copy()
                    y[i] = np.clip(y[i] + sign * step, 0, 1)
                    if y[i] != x[i]:
                        cands.append(y)
                losses = s.evaluate([to_theta(y, disc) for y in cands])
                if losses and min(losses) < best:
                    best = min(losses)
                    x = cands[int(np.argmin(losses))]
                    improved = True
                if s.left() <= 0:
                    return
    return


def cmaes(s, x0, disc, sigma=0.3, seed=0):
    """A small bounded CMA-ES (Hansen's purecma recipe) in [0, 1]^n."""
    rng = np.random.default_rng(seed)
    n = len(x0)
    lam = 4 + int(3 * np.log(n))
    mu = lam // 2
    w = np.log(mu + 0.5) - np.log(np.arange(1, mu + 1))
    w /= w.sum()
    mueff = 1 / (w ** 2).sum()
    cc = (4 + mueff / n) / (n + 4 + 2 * mueff / n)
    cs = (mueff + 2) / (n + mueff + 5)
    c1 = 2 / ((n + 1.3) ** 2 + mueff)
    cmu = min(1 - c1, 2 * (mueff - 2 + 1 / mueff) / ((n + 2) ** 2 + mueff))
    damps = 1 + 2 * max(0, np.sqrt((mueff - 1) / (n + 1)) - 1) + cs
    chin = np.sqrt(n) * (1 - 1 / (4 * n) + 1 / (21 * n * n))
    m = x0.copy()
    pc = np.zeros(n)
    ps = np.zeros(n)
    C = np.eye(n)
    B = np.eye(n)
    D = np.ones(n)
    gen = 0
    while s.left() > 0:
        z = rng.standard_normal((lam, n))
        y = z @ (B * D).T
        xs = np.clip(m + sigma * y, 0, 1)
        losses = s.evaluate([to_theta(xi, disc) for xi in xs])
        if len(losses) < lam:
            return
        order = np.argsort(losses)
        yw = (w[:, None] * ((xs[order[:mu]] - m) / sigma)).sum(axis=0)
        m = m + sigma * yw
        invsqrt = B @ np.diag(1 / D) @ B.T
        ps = (1 - cs) * ps + np.sqrt(cs * (2 - cs) * mueff) * invsqrt @ yw
        gen += 1
        hsig = np.linalg.norm(ps) / np.sqrt(1 - (1 - cs) ** (2 * gen)) / chin < 1.4 + 2 / (n + 1)
        pc = (1 - cc) * pc + hsig * np.sqrt(cc * (2 - cc) * mueff) * yw
        artmp = (xs[order[:mu]] - m + sigma * yw) / sigma
        C = (1 - c1 - cmu) * C + c1 * (np.outer(pc, pc) + (1 - hsig) * cc * (2 - cc) * C) \
            + cmu * (artmp.T * w) @ artmp
        sigma *= np.exp((cs / damps) * (np.linalg.norm(ps) / chin - 1))
        C = np.triu(C) + np.triu(C, 1).T
        D2, B = np.linalg.eigh(C)
        D = np.sqrt(np.maximum(D2, 1e-20))


def run(method, renderer, ref, notes, objective, budget, model, seed=1):
    s = Search(renderer, ref, notes, objective, budget)
    if method.startswith("model"):
        raise ValueError("model proposals are not part of the search baseline")
    if method.startswith("explore+"):
        s.evaluate([lab.blank_theta()])
    start = lab.default_theta()
    x, disc = from_theta(start)
    if method.startswith("explore+"):
        # Random exploration over all choices, then a local refinement of the best.
        rng = np.random.default_rng(seed)
        explore = int(budget * 0.4)
        while s.used < explore:
            s.evaluate([dict(targets.random_theta(rng), octave=0)
                        for _ in range(min(24, explore - s.used))])
        x, disc = from_theta(s.best[1])
        if method == "explore+coord":
            coord(s, x, disc, steps=(0.2, 0.1, 0.05))
            if s.best[1] is not None:
                x, disc = from_theta(s.best[1])
            rng = np.random.default_rng(seed + 100000)
            while s.left() > 0:
                count = min(24, s.left())
                trials = np.clip(x + rng.normal(0, 0.05, (count, len(x))), 0, 1)
                s.evaluate([to_theta(y, disc) for y in trials])
                if s.best[1] is not None:
                    x, disc = from_theta(s.best[1])
        else:
            cmaes(s, x, disc, sigma=0.12, seed=seed)
    elif method == "random":
        rng = np.random.default_rng(seed)
        while s.left() > 0:
            s.evaluate([dict(targets.random_theta(rng), octave=0)
                        for _ in range(min(24, s.left()))])
    elif method == "coord":
        disc = structure_scan(s, x, disc)
        coord(s, x, disc)
    elif method == "cmaes":
        disc = structure_scan(s, x, disc)
        cmaes(s, x, disc, sigma=0.3, seed=seed)
    return s.best[1], s.used


def param_error(truth, theta, active):
    cont = [abs(truth[n] - theta[n]) / (hi - lo) for n, lo, hi in lab.CONT if n in active]
    disc = [truth[k] == theta[k] for k in lab.DISC]
    return float(np.mean(cont)) if cont else 0.0, float(np.mean(disc))


def test_set(count, seed=777):
    rng = np.random.default_rng(seed)
    out = []
    for name, theta in targets.TARGETS.items():
        t = lab.default_theta()
        t.update(theta)
        out.append((name, t, targets.notes_for(name), targets.ACTIVE[name]))
    for i in range(count):
        t = targets.random_theta(rng)
        out.append(("random%d" % i, t, targets.random_notes(rng), lab.CONT_NAMES))
    return out


def held_notes(notes):
    notes = list(notes)
    if len(notes) == 1:
        notes.append([notes[0][0] + 7, 1.6, 2.2])
    if len({n[0] for n in notes}) == 1:
        notes[1] = [notes[1][0] + 7, notes[1][1], notes[1][2]]
    return [[n[0] + 5, n[1], round(min(n[2] + (n[2] - n[1]) * 0.25, 3.3), 6)]
            for n in notes[:2]]


def analysis_notes(notes, theta):
    return [[n[0] + 12 * theta["octave"], n[1], n[2]] for n in notes]


def gap(reference, exact, candidate, blank):
    b = ob.auditory_distance(reference, blank)
    f = ob.auditory_distance(reference, exact)
    r = ob.auditory_distance(reference, candidate)
    return (b - r) / (b - f) if b - f > 1e-12 else float("nan")


def main(methods, budget, objective_name, randoms, conds):
    objective = ob.OBJECTIVES[objective_name]
    model = None
    renderer = lab.Renderer(workers=int(os.environ.get("PRISM_WORKERS", "6")))
    results = []
    try:
        for name, truth, notes, active in test_set(randoms):
            clean = renderer.render(lab.ops_from(truth), notes, targets.FRAMES)
            refs = {"clean": clean}
            demucs = os.path.join(lab.LAB, "demucs", name + ".npy")
            if "demucs" in conds and os.path.exists(demucs):
                refs["demucs"] = np.load(demucs).astype(np.float64)[:len(clean)]
            if "sim" in conds:
                bleed = np.load(os.path.join(lab.LAB, "bleed.npy"))[:len(clean)]
                refs["sim"] = targets.simulate_separation(clean, bleed, seed=len(name))
            for cond, ref in refs.items():
                if cond not in conds:
                    continue
                base = renderer.render([], notes, targets.FRAMES)
                row0 = dict(target=name, cond=cond, method="blank", renders=1,
                            score=100 / (1 + ob.current_loss(ref, base)),
                            logmel=ob.mel_loss(ref, base))
                row0["param_err"], row0["disc_acc"] = param_error(truth, lab.default_theta(), active)
                results.append(row0)
                for method in methods:
                    t0 = time.time()
                    theta, used = run(method, renderer, ref, notes, objective, budget, model)
                    final = renderer.render(lab.ops_from(theta), notes, targets.FRAMES)
                    pe, da = param_error(truth, theta, active)
                    row = dict(target=name, cond=cond, method=method, renders=used,
                               seconds=time.time() - t0,
                               score=100 / (1 + ob.current_loss(ref, final)),
                               clean_score=100 / (1 + ob.current_loss(clean, final)),
                               logmel=ob.mel_loss(ref, final),
                               clean_logmel=ob.mel_loss(clean, final),
                               param_err=pe, disc_acc=da)
                    results.append(row)
                    print(json.dumps({k: (round(v, 3) if isinstance(v, float) else v)
                                      for k, v in row.items()}), flush=True)
    finally:
        renderer.close()
    out = os.path.join(lab.LAB, "search_%s_%d.json" % (objective_name, budget))
    with open(out, "w") as f:
        json.dump(results, f)
    summarize(results)


def summarize(results):
    print("\ncond method: mean score | clean score | clean logmel | param err | discrete acc | renders | s")
    for cond in sorted(set(r["cond"] for r in results)):
        for method in dict.fromkeys(r["method"] for r in results):
            rows = [r for r in results if r["cond"] == cond and r["method"] == method]
            if not rows:
                continue
            def mean(k):
                v = [r[k] for r in rows if k in r]
                return np.mean(v) if v else float("nan")
            print("%-7s %-17s %5.1f | %5.1f | %.3f | %.3f | %.2f | %4.0f | %5.1f" % (
                cond, method, mean("score"), mean("clean_score"), mean("clean_logmel"),
                mean("param_err"), mean("disc_acc"), mean("renders"), mean("seconds")))


if __name__ == "__main__":
    import argparse
    p = argparse.ArgumentParser()
    p.add_argument("--methods", default="coord,cmaes,random,explore+coord")
    p.add_argument("--budget", type=int, default=200)
    p.add_argument("--objective", default="combined")
    p.add_argument("--randoms", type=int, default=8)
    p.add_argument("--conds", default="clean")
    a = p.parse_args()
    main(a.methods.split(","), a.budget, a.objective, a.randoms, a.conds.split(","))
