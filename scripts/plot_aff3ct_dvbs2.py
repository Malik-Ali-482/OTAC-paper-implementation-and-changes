from pathlib import Path
import re

import matplotlib.pyplot as plt
import pandas as pd


ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "third_party" / "aff3ct-dvbs2" / "build"
OUT = ROOT / "results"
PLOTS = OUT / "plots"
OUT.mkdir(exist_ok=True)
PLOTS.mkdir(exist_ok=True)

RUNS = [
    ("OTAC_R4_correct.log", 1),
    ("OTAC_R4_trial2.log", 2),
    ("OTAC_R4_trial3.log", 3),
    ("OTAC_R8.log", 1),
    ("OTAC_R8_trial2.log", 2),
    ("OTAC_R8_trial3.log", 3),
]
row_pattern = re.compile(
    r"^\s*([0-9.]+)\s*\|\s*([0-9.]+)\s*\|\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*([0-9.eE+-]+)\s*\|\s*([0-9.eE+-]+)\s*\|\|\s*([0-9.]+)\s*\|"
)
rows = []
for filename, trial in RUNS:
    log = (BUILD / filename).read_text(errors="replace")
    scheduler_match = re.search(r"Run (OTAC|GR) scheduler \(R = (\d+)\)", log)
    matching_rows = [row_pattern.match(line) for line in log.splitlines()]
    matching_rows = [m for m in matching_rows if m]
    if not scheduler_match or not matching_rows:
        raise RuntimeError(f"Could not parse scheduler/results from {filename}")
    m = matching_rows[-1]
    rows.append(
        {
            "scheduler": scheduler_match.group(1),
            "R": int(scheduler_match.group(2)),
            "trial": trial,
            "EbN0_dB": float(m.group(2)),
            "frames": int(m.group(3)),
            "bit_errors": int(m.group(4)),
            "frame_errors": int(m.group(5)),
            "BER": float(m.group(6)),
            "FER": float(m.group(7)),
            "throughput_Mbps": float(m.group(8)),
            "log_file": filename,
        }
    )

df = pd.DataFrame(rows).sort_values(["R", "trial"])
csv_path = OUT / "dvbs2_aff3ct_runs.csv"
df.to_csv(csv_path, index=False)

fig, ax = plt.subplots(figsize=(8.5, 5.2))
for r, color, marker in [(4, "#2676b8", "o"), (8, "#e47722", "s")]:
    subset = df[(df.scheduler == "OTAC") & (df.R == r)]
    x = [r] * len(subset)
    jitter = [(-0.12 + i * 0.12) for i in range(len(subset))]
    ax.scatter([a + b for a, b in zip(x, jitter)], subset.throughput_Mbps,
               color=color, marker=marker, s=65, label=f"R={r} trials")
    ax.plot([r - 0.18, r + 0.18], [subset.throughput_Mbps.median()] * 2,
            color=color, linewidth=2.5)
    ax.annotate(f"median {subset.throughput_Mbps.median():.2f}",
                xy=(r, subset.throughput_Mbps.median()),
                xytext=(8, 7) if r == 4 else (-8, 7),
                textcoords="offset points", ha="left" if r == 4 else "right",
                va="center", fontsize=9, color=color)
ax.set_xticks([4, 8])
ax.set_xlabel("AFF3CT/StreamPU scheduler resource budget R")
ax.set_ylabel("Receiver simulated throughput (Mb/s)")
ax.set_title("Real DVB-S2 receiver chain: OTAC scheduler (3 runs per budget)")
ax.grid(axis="y", alpha=0.25)
ax.legend(frameon=False, ncol=2, loc="upper left")
fig.subplots_adjust(left=0.12, right=0.97, top=0.87, bottom=0.25)
fig.text(0.12, 0.04,
         "File-based AWGN, QPSK 8/9, Eb/N0≈4 dB; same noisy input in each run.\n"
         "Final BER 3.94e-3, FER 5.93e-2. Descriptive results from one laptop session.",
         fontsize=8.5, va="bottom")
fig.savefig(PLOTS / "fig_dvbs2_aff3ct.png", dpi=180)

CONTROLLED_RUNS = [
    ("equalwork_OTAC_R4.log", 962, 128831040),
    ("equalwork_GR_R4.log", 2267, 303596640),
    ("equalwork_OTAC_R8.log", 962, 128831040),
    ("equalwork_GR_R8.log", 4008, 536751360),
]
controlled_rows = []
for filename, input_frames, input_bytes in CONTROLLED_RUNS:
    log = (BUILD / filename).read_text(errors="replace")
    scheduler_match = re.search(r"Run (OTAC|GR) scheduler \(R = (\d+)\)", log)
    matching_rows = [row_pattern.match(line) for line in log.splitlines()]
    matching_rows = [m for m in matching_rows if m]
    if not scheduler_match or not matching_rows:
        raise RuntimeError(f"Could not parse controlled result from {filename}")
    m = matching_rows[-1]
    controlled_rows.append(
        {
            "scheduler": scheduler_match.group(1),
            "R": int(scheduler_match.group(2)),
            "input_file_frames": input_frames,
            "input_file_bytes": input_bytes,
            "decoded_frames": int(m.group(3)),
            "BER": float(m.group(6)),
            "FER": float(m.group(7)),
            "throughput_Mbps": float(m.group(8)),
            "log_file": filename,
        }
    )
controlled = pd.DataFrame(controlled_rows)
controlled.to_csv(OUT / "dvbs2_equal_frames.csv", index=False)

fig, ax = plt.subplots(figsize=(8, 5))
labels = [f"{r.scheduler}\nR={r.R}" for r in controlled.itertuples()]
colors = ["#2676b8" if s == "OTAC" else "#d5534a" for s in controlled.scheduler]
bars = ax.bar(labels, controlled.throughput_Mbps, color=colors, width=0.62)
for bar, value in zip(bars, controlled.throughput_Mbps):
    ax.text(bar.get_x() + bar.get_width() / 2, value + 0.08, f"{value:.2f}",
            ha="center", va="bottom", fontsize=9)
ax.set_ylabel("Receiver simulated throughput (Mb/s)")
ax.set_title("DVB-S2 scheduler comparison with matched decoded frames")
ax.set_ylim(0, max(controlled.throughput_Mbps) * 1.23)
ax.grid(axis="y", alpha=0.25)
fig.subplots_adjust(left=0.12, right=0.97, top=0.88, bottom=0.22)
fig.text(0.12, 0.04,
         "One run each; F=1; 435–436 decoded frames per run; finite AWGN sample near 4 dB.\n"
         "Input file lengths were scaled per scheduler to equalize processed frames; exploratory only.",
         fontsize=8.5, va="bottom")
fig.savefig(PLOTS / "fig_dvbs2_equal_frames.png", dpi=180)
print(df.to_string(index=False))
print(controlled.to_string(index=False))
print(f"Wrote {csv_path}, {PLOTS / 'fig_dvbs2_aff3ct.png'}, and {OUT / 'dvbs2_equal_frames.csv'}")
