import sys


def load(path, fs=8008.0, n=1024):
    dt = n / fs
    wins = {}
    last = 0
    for line in open(path):
        if line.startswith("AUD a "):
            d = dict(kv.split("=") for kv in line.split()[2:])
            i = round(float(d["t"]) / dt)
            wins[i] = (float(d["f0"]), float(d["rms"]), float(d["ton"]))
            last = max(last, i)
        elif line.startswith("AUD f "):
            d = dict(kv.split("=") for kv in line.split()[2:] if "=" in kv and "," not in kv)
            i = int(d["seq"])
            wins[i] = (float(d["f0"]), float(d["rms"]), float(d["ton"]))
            last = max(last, i)
    out = []
    for i in range(last + 1):
        if i in wins:
            out.append(wins[i])
        else:
            out.append((0.0, 35.0, 0.03))
    return out


def run(wins, p):
    hist = []
    events = []
    cool = {}
    for idx, (f0, rms, ton) in enumerate(wins):
        active = rms > p["k"] * 35.0
        hist.append((f0, rms, ton, active))
        hist = hist[-32:]
        t = idx * 1024 / 8008.0
        baby_hits = 0
        run_len = 0
        best_run = 0
        glides = steps = 0
        prev = None
        fsum = 0
        for f, r, tn, a in hist:
            like = a and tn >= p["ton"] and p["flo"] <= f <= p["fhi"]
            if like:
                baby_hits += 1
                fsum += f
                run_len += 1
                best_run = max(best_run, run_len)
                if prev is not None:
                    steps += 1
                    if abs(f - prev) > 0.015 * prev:
                        glides += 1
                prev = f
            else:
                run_len = 0
                prev = None
        ok = baby_hits >= p["hits"] and steps > 0 and glides * 2 >= steps and best_run >= p["run"]
        if ok and t - cool.get("baby", -99) >= 5:
            cool["baby"] = t
            events.append((round(t, 2), "baby", round(fsum / baby_hits)))
    return events


if __name__ == "__main__":
    p = dict(k=2.1, ton=0.45, flo=float(sys.argv[1]), fhi=float(sys.argv[2]), hits=int(sys.argv[3]), run=int(sys.argv[4]))
    for name in sys.argv[5:]:
        ev = run(load(name), p)
        print(f"{name.split('/')[-1]:24s} baby events={len(ev)} {ev}")
