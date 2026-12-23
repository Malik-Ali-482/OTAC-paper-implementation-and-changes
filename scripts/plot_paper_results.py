import os
import pandas as pd
import numpy as np
import matplotlib.pyplot as plt

os.makedirs("results/plots", exist_ok=True)


def plot_exec_time():
    df = pd.read_csv("results/exec_time.csv")
    agg = df.groupby(["algo", "N"])["time_sec"].agg(["mean", "std"]).reset_index()

    fig, ax = plt.subplots(figsize=(8, 5))
    order = ["OTAC", "Nicol", "RPTm", "RBm", "DP", "DP_opt"]
    styles = {
        "OTAC": ("o-", "#1f77b4"),
        "Nicol": ("x--", "#ff7f0e"),
        "RPTm": ("^-", "#2ca02c"),
        "RBm": ("s-", "#9467bd"),
        "DP": ("D-", "#d62728"),
        "DP_opt": ("v:", "#8c564b"),
    }
    for algo in order:
        sub = agg[agg["algo"] == algo].sort_values("N")
        if sub.empty:
            continue
        fmt, col = styles[algo]
        ax.errorbar(
            sub["N"],
            sub["mean"],
            yerr=sub["std"],
            fmt=fmt,
            color=col,
            label=algo,
            capsize=3,
            linewidth=1.5,
            markersize=5,
        )

    ax.set_xscale("log", base=2)
    ax.set_yscale("log")
    ax.set_xlabel("Chain Length N (R=128, SR=0.2)")
    ax.set_ylabel("Execution Time (s)")
    ax.set_title("Fig. 3 Reproduction: Scheduler Execution Time vs. N")
    ax.grid(True, which="both", linestyle="--", alpha=0.4)
    ax.legend()
    plt.tight_layout()
    plt.savefig("results/plots/fig3_exec_time.png", dpi=160)
    plt.close()

    print("\n--- Execution Time Summary (ms) ---")
    for n in [16, 64, 512, 4096]:
        sub = agg[agg["N"] == n]
        if not sub.empty:
            vals = ", ".join(f"{r.algo}: {r['mean']*1000:.3f} ms" for _, r in sub.iterrows())
            print(f"N={n:4d}: {vals}")


def plot_sim_55k():
    df = pd.read_csv("results/sim_55k.csv")
    Rs = [5, 10, 15, 20, 25]
    algos = ["RPTm", "RBm", "Nicol"]
    srs = sorted(df["SR"].unique())

    # Fig 4: 3x5 grid
    fig, axes = plt.subplots(len(algos), len(Rs), figsize=(16, 9), sharex=True, sharey=True)
    colors = {"optimal": "#4c9f70", "excess": "#f0ad4e", "suboptimal": "#6c757d"}

    for i, algo in enumerate(algos):
        for j, R in enumerate(Rs):
            ax = axes[i, j]
            sub = df[(df["algo"] == algo) & (df["R"] == R)]
            counts = (
                sub.groupby(["SR", "quality"]).size().unstack(fill_value=0)
                .reindex(index=srs, columns=["optimal", "excess", "suboptimal"], fill_value=0)
            )
            x = np.arange(len(srs))
            b1 = counts["optimal"].values
            b2 = counts["excess"].values
            b3 = counts["suboptimal"].values

            ax.bar(x, b1, color=colors["optimal"], label="Optimal")
            ax.bar(x, b2, bottom=b1, color=colors["excess"], label="Excess")
            ax.bar(x, b3, bottom=b1 + b2, color=colors["suboptimal"], label="Suboptimal")

            if i == 0:
                ax.set_title(f"R = {R}")
            if j == 0:
                ax.set_ylabel(f"{algo}\n# chains")
            if i == len(algos) - 1:
                ax.set_xticks(x[::2])
                ax.set_xticklabels([f"{s:.1f}" for s in srs[::2]], rotation=45, fontsize=8)
                ax.set_xlabel("SR")

    handles, labels = axes[0, 0].get_legend_handles_labels()
    fig.legend(handles, labels, loc="upper center", ncol=3, bbox_to_anchor=(0.5, 0.99))
    fig.suptitle("Fig. 4 Reproduction: Schedule Quality vs. OTAC (55,000 Scenarios)", y=1.02)
    plt.tight_layout()
    plt.savefig("results/plots/fig4_sim_quality.png", dpi=160, bbox_inches="tight")
    plt.close()

    # Check OTAC optimality across all 55,000
    otac_sub = df[df["algo"] == "OTAC"]
    print("\n--- 55k Simulation Quality Counts ---")
    print("OTAC quality breakdown:", otac_sub["quality"].value_counts().to_dict())
    for algo in algos:
        vc = df[df["algo"] == algo]["quality"].value_counts().to_dict()
        print(f"{algo:5s}: {vc}")

    # Fig 5: Resource usage histograms for R=20, SR=0.5 & 0.9
    fig, axes = plt.subplots(3, 2, figsize=(11, 9), sharex=True)
    for row, algo in enumerate(["OTAC", "RBm", "Nicol"]):
        for col, sr in enumerate([0.5, 0.9]):
            ax = axes[row, col]
            sub = df[(df["algo"] == algo) & (df["R"] == 20) & (np.isclose(df["SR"], sr))]
            bins = np.arange(1, 22) - 0.5
            for qual, c in [("optimal", "#4c9f70"), ("excess", "#f0ad4e"), ("suboptimal", "#6c757d")]:
                qsub = sub[sub["quality"] == qual]
                if not qsub.empty:
                    ax.hist(qsub["R_used"], bins=bins, alpha=0.75, label=qual, color=c)
            ax.set_title(f"{algo} (R=20, SR={sr}, avg R'={sub['R_used'].mean():.2f})")
            ax.set_ylabel("Count")
            if row == 2:
                ax.set_xlabel("# Resources Used (R')")
            ax.legend(fontsize=8)
    plt.suptitle("Fig. 5 Reproduction: Resource Usage Distribution (R=20)")
    plt.tight_layout()
    plt.savefig("results/plots/fig5_resources_r20.png", dpi=160)
    plt.close()

    # Fig 6: Throughput (FPS) & FPS difference for R=10, 20, SR=0.5
    fig, axes = plt.subplots(2, 4, figsize=(15, 6))
    for row, R in enumerate([10, 20]):
        sub = df[(df["R"] == R) & (np.isclose(df["SR"], 0.5))]
        otac = sub[sub["algo"] == "OTAC"].set_index("chain_id")["fps"]
        axes[row, 0].hist(otac, bins=25, color="#1f77b4", alpha=0.8)
        axes[row, 0].set_title(f"OTAC FPS (R={R}, avg={otac.mean():.1f})")
        axes[row, 0].set_xlabel("Throughput (FPS)")
        axes[row, 0].set_ylabel("Scenario count")

        for col, algo in enumerate(["RPTm", "RBm", "Nicol"], start=1):
            asub = sub[(sub["algo"] == algo) & (sub["quality"] == "suboptimal")].set_index("chain_id")
            diff = otac.loc[asub.index] - asub["fps"]
            axes[row, col].hist(diff, bins=25, color="#ff7f0e", alpha=0.8)
            avg_d = diff.mean() if len(diff) > 0 else 0.0
            axes[row, col].set_title(f"OTAC - {algo} (R={R}, n={len(diff)}, avg={avg_d:.1f})")
            axes[row, col].set_xlabel("Throughput diff (FPS)")
    plt.suptitle("Fig. 6 Reproduction: OTAC Throughput & Suboptimal Losses (SR=0.5)")
    plt.tight_layout()
    plt.savefig("results/plots/fig6_throughput_fps.png", dpi=160)
    plt.close()


def plot_dvbs2():
    df = pd.read_csv("results/dvbs2_sim.csv")
    fig, ax = plt.subplots(figsize=(8, 5))
    for algo, fmt in [("OTAC", "o-"), ("RBm", "s--"), ("RPTm", "^-"), ("Nicol", "x-")]:
        sub = df[df["algo"] == algo].sort_values("R")
        ax.plot(sub["R"], sub["mbps"], fmt, label=algo, markersize=4, linewidth=1.5)
    ax.set_xlabel("Available Resources R")
    ax.set_ylabel("Simulated Throughput (Mbps)")
    ax.set_title("Fig. 7 Reproduction: DVB-S2 Simulated Throughput vs. R")
    ax.grid(True, linestyle="--", alpha=0.4)
    ax.legend()
    plt.tight_layout()
    plt.savefig("results/plots/fig7_dvbs2_sim.png", dpi=160)
    plt.close()

    print("\n--- DVB-S2 Simulated Best (R=18 and R=25) ---")
    print(df[df["R"].isin([18, 25])][["R", "algo", "period_us", "mbps", "R_used", "schedule"]].to_string(index=False))


if __name__ == "__main__":
    plot_exec_time()
    plot_sim_55k()
    plot_dvbs2()
    print("\nSaved all Phase 2 plots to results/plots/")
