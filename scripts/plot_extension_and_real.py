import os
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt
from scipy.stats import mannwhitneyu

os.makedirs("results/plots", exist_ok=True)


def plot_real_and_ext():
    cal = pd.read_csv("results/calibration.csv").iloc[0]
    df = pd.read_csv("results/real_pipeline_bench.csv")
    opt = pd.read_csv("results/ext_optimality.csv")

    print("=== Calibrated Hardware Parameters ===")
    print(cal.to_dict())

    print("\n=== Modified OTAC vs Modified DP Optimality ===")
    print(opt["status"].value_counts().to_string())
    opt["SR_band"] = pd.cut(
        opt["SR"], bins=[-0.001, 0.2, 0.4, 0.6, 0.8, 1.001],
        labels=["0-0.2", "0.2-0.4", "0.4-0.6", "0.6-0.8", "0.8-1.0"],
        include_lowest=True,
    )
    print("\nStatus counts by stateless-ratio band:")
    print(pd.crosstab(opt["SR_band"], opt["status"]).to_string())
    print("\nSuboptimal period penalty (percent):")
    print(opt.loc[opt["status"] == "suboptimal", "period_penalty_pct"].describe().to_string())

    # Summarize where the extension changes OTAC's original optimality.
    status_by_r = pd.crosstab(opt["R"], opt["status"], normalize="index") * 100.0
    fig, (ax1, ax2, ax3) = plt.subplots(1, 3, figsize=(16, 4.8))
    bottom = np.zeros(len(status_by_r))
    for status, color in [("optimal", "#2ca02c"), ("excess", "#ffbf00"), ("suboptimal", "#d62728"), ("invalid", "#7f7f7f")]:
        if status not in status_by_r.columns:
            continue
        values = status_by_r[status].to_numpy()
        ax1.bar(status_by_r.index.astype(str), values, bottom=bottom, label=status, color=color)
        bottom += values
    ax1.set_xlabel("Resource budget R")
    ax1.set_ylabel("Chains (%)")
    ax1.set_title("Modified OTAC vs Modified DP")
    ax1.legend()
    ax1.grid(True, axis="y", alpha=0.3)
    # Heatmap reveals which stateless-ratio/resource regions create failures.
    opt["is_suboptimal"] = (opt["status"] == "suboptimal").astype(float)
    heat = opt.pivot_table(index="SR_band", columns="R", values="is_suboptimal", aggfunc="mean", observed=True) * 100.0
    im = ax2.imshow(heat.to_numpy(), aspect="auto", origin="lower", cmap="Reds", vmin=0, vmax=100)
    ax2.set_xticks(np.arange(len(heat.columns)), labels=heat.columns.astype(str))
    ax2.set_yticks(np.arange(len(heat.index)), labels=heat.index.astype(str))
    ax2.set_xlabel("Resource budget R")
    ax2.set_ylabel("Stateless-ratio band")
    ax2.set_title("Suboptimal chains (%)")
    for iy in range(len(heat.index)):
        for ix in range(len(heat.columns)):
            ax2.text(ix, iy, f"{heat.iloc[iy, ix]:.0f}", ha="center", va="center", fontsize=8,
                     color="white" if heat.iloc[iy, ix] > 55 else "black")
    fig.colorbar(im, ax=ax2, label="Suboptimal chains (%)")

    penalty_by_r = [opt.loc[(opt["R"] == r) & (opt["status"] == "suboptimal"), "period_penalty_pct"]
                    for r in sorted(opt["R"].unique())]
    ax3.boxplot(penalty_by_r, tick_labels=sorted(opt["R"].unique()), showfliers=False,
                showmeans=True, meanprops={"marker": "D", "markerfacecolor": "white", "markeredgecolor": "black"})
    ax3.set_xlabel("Resource budget R")
    ax3.set_ylabel("Period penalty (%)")
    ax3.set_title("Penalty when OTAC is suboptimal")
    ax3.grid(True, axis="y", alpha=0.3)
    fig.tight_layout()
    fig.savefig("results/plots/fig_extension_optimality.png", dpi=160)
    plt.close(fig)

    # Summaries include robust IQR bars and preserve the individual trial dots.
    agg = df.groupby(["R", "algo"]).agg(
        measured_mean=("measured_fps", "mean"),
        measured_std=("measured_fps", "std"),
        measured_median=("measured_fps", "median"),
        measured_q25=("measured_fps", lambda s: s.quantile(0.25)),
        measured_q75=("measured_fps", lambda s: s.quantile(0.75)),
        sim_orig=("sim_orig_fps", "first"),
        sim_ext=("sim_ext_fps", "first"),
        speedup=("speedup", "mean"),
        efficiency=("efficiency_pct", "mean"),
        gap_orig=("gap_orig_pct", "mean"),
        gap_ext=("gap_ext_pct", "mean"),
        R_used=("R_used", "first"),
        pinning_ok=("pinning_ok", lambda s: (s.astype(str).str.lower() == "true").all()),
        checksum_ok=("checksum_ok", lambda s: (s.astype(str).str.lower() == "true").all()),
    ).reset_index()

    colors = {"OTAC_orig": "#1f77b4", "OTAC_ext": "#ff7f0e", "DP_ext": "#2ca02c"}
    markers = {"OTAC_orig": "o", "OTAC_ext": "s", "DP_ext": "^"}
    fig, axes = plt.subplots(1, 2, figsize=(14, 5.2), sharey=True)
    for ax, r_values, title in [
        (axes[0], [1, 2, 3, 4], "Physical-core budgets (R=1-4)"),
        (axes[1], [5, 6, 7, 8], "SMT-enabled budgets (R=5-8)"),
    ]:
        for algo in ["OTAC_orig", "OTAC_ext", "DP_ext"]:
            sub = agg[(agg["algo"] == algo) & (agg["R"].isin(r_values))].sort_values("R")
            if sub.empty:
                continue
            yerr = np.vstack([sub["measured_median"] - sub["measured_q25"],
                              sub["measured_q75"] - sub["measured_median"]])
            ax.errorbar(sub["R"], sub["measured_median"], yerr=yerr, fmt=markers[algo] + "-",
                        color=colors[algo], capsize=3, linewidth=1.5,
                        label=f"{algo} measured (median, IQR)")
            for _, row in sub.iterrows():
                trials = df[(df["R"] == row["R"]) & (df["algo"] == algo)]["measured_fps"]
                jitter = np.linspace(-0.045, 0.045, len(trials))
                ax.scatter(row["R"] + jitter, trials, color=colors[algo], alpha=0.24, s=13, linewidths=0)

        orig_sim = agg[(agg["algo"] == "OTAC_orig") & (agg["R"].isin(r_values))].sort_values("R")
        ext_sim = agg[(agg["algo"] == "DP_ext") & (agg["R"].isin(r_values))].sort_values("R")
        ax.plot(orig_sim["R"], orig_sim["sim_orig"], "k--", alpha=0.75, label="Original model prediction")
        ax.plot(ext_sim["R"], ext_sim["sim_ext"], color="#9467bd", linestyle="-.", alpha=0.85,
                label="HT+overhead model prediction")
        ax.set_xticks(r_values)
        ax.set_xlabel("Resource budget R")
        ax.set_title(title)
        ax.grid(True, linestyle="--", alpha=0.35)
    axes[0].set_ylabel("Throughput (frames/s)")
    axes[1].legend(fontsize=8, loc="upper left")
    fig.suptitle(f"Measured throughput with trial spread (n={df['trial'].nunique()} per configuration)")
    fig.tight_layout()
    fig.savefig("results/plots/fig_real_and_extension.png", dpi=180)
    plt.close(fig)

    # Model accuracy shown as measured/predicted ratio; 1.0 is exact.
    fig, ax = plt.subplots(figsize=(10, 5))
    ratio_specs = [
        ("OTAC_orig", "gap_orig_pct", "#1f77b4", "OTAC original model"),
        ("OTAC_orig", "gap_ext_pct", "#9467bd", "OTAC extension model"),
        ("OTAC_ext", "gap_ext_pct", "#ff7f0e", "Modified OTAC model"),
        ("DP_ext", "gap_ext_pct", "#2ca02c", "Modified DP model"),
    ]
    for algo, gap_col, color, label in ratio_specs:
        sub = df[df["algo"] == algo].copy()
        sub["ratio"] = 1.0 - sub[gap_col] / 100.0
        stats = sub.groupby("R")["ratio"].agg(
            median="median", q25=lambda s: s.quantile(0.25), q75=lambda s: s.quantile(0.75)
        ).reset_index()
        ax.errorbar(stats["R"], stats["median"],
                    yerr=np.vstack([stats["median"] - stats["q25"], stats["q75"] - stats["median"]]),
                    marker="o", linewidth=1.4, capsize=3, color=color, label=label)
    ax.axhline(1.0, color="black", linestyle="--", linewidth=1, label="Exact prediction")
    ax.axvline(int(cal["physical_cores"]), color="gray", linestyle=":", label="Physical-core limit")
    ax.set_xlabel("Resource budget R")
    ax.set_ylabel("Measured / predicted throughput")
    ax.set_title("Prediction ratio (median and IQR; 1.0 is exact)")
    ax.set_xticks(sorted(df["R"].unique()))
    ax.grid(True, alpha=0.3)
    ax.legend(fontsize=8, ncol=2)
    fig.tight_layout()
    fig.savefig("results/plots/fig_prediction_ratio.png", dpi=180)
    plt.close(fig)

    # Show calibration repeat values separately from the parameters used by the run.
    repeats = pd.read_csv("results/calibration_repeats.csv")
    params = [
        ("ht_slowdown_alpha", "SMT slowdown α", "×"),
        ("stage_overhead_us", "Stage overhead δ", "µs / boundary"),
        ("rep_overhead_us", "Replica overhead", "µs / replica"),
    ]
    fig, axes = plt.subplots(1, 3, figsize=(12, 4))
    for ax, (col, title, unit) in zip(axes, params):
        ax.scatter(np.arange(1, len(repeats) + 1), repeats[col], s=45, color="#1f77b4", label="Repeat calibrations")
        ax.scatter([len(repeats) + 1], [cal[col]], s=85, marker="D", color="#d62728", label="Pipeline run used")
        ax.set_xticks(list(range(1, len(repeats) + 2)), labels=[f"{i}" for i in range(1, len(repeats) + 1)] + ["used"])
        ax.set_ylabel(unit)
        ax.set_title(title)
        ax.grid(True, axis="y", alpha=0.3)
    axes[0].legend(fontsize=8)
    fig.suptitle("Calibration variability across independent runs")
    fig.tight_layout()
    fig.savefig("results/plots/fig_calibration_variability.png", dpi=180)
    plt.close(fig)

    print("\n=== Real Pipeline Summary Table ===")
    print(agg[["R", "algo", "R_used", "sim_orig", "sim_ext", "measured_mean", "measured_median", "measured_q25", "measured_q75", "speedup", "efficiency", "gap_orig", "gap_ext", "pinning_ok", "checksum_ok"]].to_string(index=False))

    # Statistical comparison at R = logical_cores (8)
    r_max = int(cal["logical_cores"])
    a = df[(df["R"] == r_max) & (df["algo"] == "OTAC_orig")]["measured_fps"]
    b = df[(df["R"] == r_max) & (df["algo"] == "DP_ext")]["measured_fps"]
    if len(a) > 0 and len(b) > 0:
        stat, pval = mannwhitneyu(a, b, alternative="two-sided")
        print(f"\nMann-Whitney U at R={r_max} (OTAC_orig vs DP_ext): U={stat}, p={pval:.4f}")
    c = df[(df["R"] == r_max) & (df["algo"] == "OTAC_ext")]["measured_fps"]
    if len(a) > 0 and len(c) > 0:
        stat, pval = mannwhitneyu(a, c, alternative="two-sided")
        print(f"Mann-Whitney U at R={r_max} (OTAC_orig vs OTAC_ext): U={stat}, p={pval:.4f}")


if __name__ == "__main__":
    plot_real_and_ext()
