# PDC Project Results Report

## Executive summary

The proposed scheduler study is implemented and its paper-scale experiments have been reproduced. OTAC matches the DP oracle on the reference cases and 6,500 generated test chains. The DVB-S2 simulated schedule at R=18 matches the paper's reported 4,861 µs period and stage allocation.

The extension is useful as a research result: once measured SMT slowdown and runtime overhead are added, Modified OTAC is no longer always optimal. Against Modified DP, it had a longer period on 321 of 1,000 generated chains (32.1%); the mean penalty among those cases was 17.6%.

A pinned, multithreaded synthetic streaming pipeline was measured on this 4-physical-core / 8-logical-CPU Windows laptop. CPU pinning and frame-completion checks passed in all 240 trials. At R=8, original OTAC and Modified DP achieved similar measured throughput (about 304 and 306 frames/s); Modified OTAC used five resources and achieved about 145 frames/s. The extension improved the original schedule's mean absolute prediction error from 53.0% to 49.0% across R=1..8, but prediction error remains large for several budgets.

## Implemented scope

- Random task-chain generation and task/stage/schedule models.
- DP, DP+, OTAC, and Nicol, RPTm, and RBm schedulers.
- Paper toy-chain and DVB-S2 workloads.
- Scheduler runtime, 55,000-scenario-per-baseline, and DVB-S2 parameter sweeps.
- Windows CPU topology detection, affinity pinning, a bounded-queue streaming runtime, calibration, and throughput measurements.
- Hyper-threading and per-stage/per-replica overhead model, Modified DP, and Modified OTAC.
- Result CSVs, plot scripts, paper reproduction plots, extension plots, and this report.
- Additional diagnostics from the plotting follow-up: individual trial points with medians/IQRs, physical-core versus SMT panels, prediction ratios, an optimality heatmap, and calibration-repeat values.

The laptop streaming chain uses calibrated synthetic compute kernels with SDR-like task weights. It is not a DVB-S2 demodulator and does not use AFF3CT/StreamPU.

## Correctness and validation

Build command: `powershell -ExecutionPolicy Bypass -File .\build.ps1`

The final build succeeded. `build/test_schedulers.exe` passed:

- Figure 1 toy cases at R=3 and R=6, including the expected periods and stage allocations.
- The paper's DVB-S2 schedule at R=18: period 4,861 µs and stage sizes `(4,1,5,7,2)` with resources `(1,1,1,14,1)`.
- 1,500 structured differential chains and 5,000 additional random chains, with DP, DP+, and OTAC matching on period and resource use; all tested baseline schedules were valid.
- Explicit large-stateful-task, R>N, and tiny-positive-weight cases.

The tiny-weight case exposed an absolute binary-search tolerance in OTAC. The implementation now uses a scale-relative tolerance, and the edge case passes.

The real-pipeline sweep ran 10 trials per scheduler and resource budget, with 60 warm-up and 200 measured frames per trial. The three scheduler variants were interleaved in rotated order. Stage-to-CPU assignment uses the underlying task-chain weights, so matching schedules receive matching CPU placement. All 240 trials reported successful affinity verification, completed all frames, and produced observable checksums.

## Paper reproduction findings

### Scheduler runtime

Median runtime from 30 trials per point:

| Chain size and scheduler | Median runtime |
|---|---:|
| OTAC, N=4,096 | 0.485 ms |
| Nicol, N=4,096 | 0.418 ms |
| DP, N=64 | 64.7 ms |
| DP+, N=512 | 16.2 ms |
| OTAC, N=64 | 0.059 ms |

The optimized DP+ extends the range well beyond the basic DP, while OTAC remains below 1 ms at N=4,096 in this run. This is consistent with the paper's runtime trend; absolute timings vary by machine.

### 1,000-chain simulation

The simulation contains 1,000 chains × 11 stateless ratios × 5 resource budgets, giving 55,000 cases for each baseline. Across the saved results:

| Scheduler | Optimal | Excess resources | Suboptimal |
|---|---:|---:|---:|
| OTAC | 55,000 (100.0%) | 0 | 0 |
| Nicol | 30,597 (55.6%) | 2,278 (4.1%) | 22,125 (40.2%) |
| RPTm | 9,805 (17.8%) | 22,032 (40.1%) | 23,163 (42.1%) |
| RBm | 7,849 (14.3%) | 20,320 (36.9%) | 26,831 (48.8%) |

Nicol found no optimal schedules in the 5,000 all-stateless cases, as expected when it cannot exploit replication.

### DVB-S2 simulation

At R=18, OTAC and DP both return a 4,861 µs period, 46.84 Mb/s, and stage sizes `(4,1,5,7,2)` with resources `(1,1,1,14,1)`. This matches the proposal's paper sanity check. The result is a model simulation using task weights from the paper, not a live radio decode.

### AFF3CT/StreamPU DVB-S2 receiver run

To check the real signal-processing chain, the official [AFF3CT DVB-S2 project](https://github.com/aff3ct/dvbs2) was built locally with UHD disabled, using its bundled [AFF3CT v4.0.0](https://github.com/aff3ct/aff3ct/tree/v4.0.0) and [StreamPU v1.8.0](https://github.com/aff3ct/streampu/tree/v1.8.0). This is newer than the paper-era software versions, so it is a reproduction attempt on the actual codebase, not an exact historical environment match.

The documented file path was run: transmitter → AWGN channel → scheduled receiver, with QPSK 8/9, `-F 8`, NMS with 10 decoder iterations, and Eb/N0 near 4 dB. The transmitter produced 563 chunks; the receiver processed 4,504 frames in each OTAC run. No SDR or over-the-air radio was used. Across three runs per resource budget, the receiver-reported global throughput was:

| OTAC resource budget | Run throughputs (Mb/s) | Median |
|---|---:|---:|
| R=4 | 11.741, 9.737, 8.817 | 9.737 |
| R=8 | 12.354, 12.837, 12.901 | 12.837 |

All six OTAC runs reported the same final BER (3.94×10⁻³) and FER (5.93×10⁻²) on the same noisy file. These are descriptive receiver measurements from one laptop session; the R=4 spread shows why more interleaved trials and tighter thermal/load control would be needed for strong performance claims.

The first GR runs did not stop at the 100-frame-error limit. The scheduled receiver disables the error monitor's stop signal (`src/mains/RX/main_sched.cpp`, around line 84), and the run used `--rad-rx-no-loop` with finite input. The finite file was exhausted; GR processed fewer decoded frames than OTAC (1,128 at R=4 and 568 at R=8, versus 4,504 for OTAC), so the initial throughput figures were not comparable.

A follow-up fixed that mismatch by using F=1 and adjusting finite input lengths so each scheduler decoded the same amount of work. One run per setting produced 435, 435, 435, and 436 decoded frames:

| Scheduler | R | Decoded frames | Receiver throughput |
|---|---:|---:|---:|
| OTAC | 4 | 435 | 4.313 Mb/s |
| GR | 4 | 435 | 1.464 Mb/s |
| OTAC | 8 | 435 | 5.759 Mb/s |
| GR | 8 | 436 | 0.578 Mb/s |

This is a controlled, equal-frame comparison, but still exploratory: one run per setting, F=1, and the finite IQ inputs were length-scaled to compensate for how much each schedule consumed. It suggests the GR schedule was much slower in this setup; it does not establish a general scheduler ranking. More repeated, interleaved runs are needed.

The run-level receiver output is summarized in `results/dvbs2_aff3ct_runs.csv` and `results/plots/fig_dvbs2_aff3ct.png`. The generated IQ and noisy files are reproducible with the commands in the upstream README; they are large and are not kept in the project results folder.

## Laptop calibration and pipeline

The final pipeline run used these calibrated parameters:

| Parameter | Value |
|---|---:|
| Physical / logical CPUs | 4 / 8 |
| Kernel calibration | 4.4065 ns/iteration |
| SMT slowdown α | 1.3738× |
| Stage handoff overhead δ | 0.187 µs per boundary |
| Replication overhead | 2.175 µs per extra replica |
| One-core baseline | 145.2 frames/s mean over 10 trials |

Three additional calibration runs gave α=1.415–1.472×, stage overhead=0.386–2.402 µs, and replica overhead=3.996–6.143 µs. These overhead estimates are sensitive to laptop timing conditions; use the final run's `calibration.csv` values to reproduce its extension results.

The highest mean measured throughput in the final sweep was about 306 frames/s at R=8, reached by both original OTAC and Modified DP. That is about 2.1× the one-core baseline. Modified OTAC selected five resources for R≥6 in this chain and measured about 142–146 frames/s, so reducing resource use hurt throughput on this particular synthetic workload.

For the *same original OTAC schedules*, adding the extension model reduced mean absolute simulated-versus-measured error from 53.0% to 49.0% across R=1..8. The improvement was uneven: at R=8 the error fell from 71.9% to 61.1%, while at R=5 it fell from 73.9% to 66.3%. Large errors remain, especially around R=2–5. The measured chain is short and synthetic; these figures should not be read as DVB-S2 radio performance.

At R=8, a two-sided Mann–Whitney U comparison gave p=0.9698 for original OTAC versus Modified DP, and p=0.0002 for original OTAC versus Modified OTAC. The interleaved run order reduces timing-order bias, but these results still describe one laptop session and ten trials per configuration.

### Speedup, parallel efficiency, and simulation-vs-measured gap

Mean values across 10 interleaved trials per `(R, scheduler)` from `results/real_pipeline_bench.csv` (relative to the 145.2 frames/s one-core baseline, where Efficiency = Speedup / R′ × 100% and Gap = (Sim − Measured) / Sim × 100%):

| R | Scheduler | R′ | Sim (orig / ext fps) | Measured (mean fps) | Speedup | Efficiency | Gap (orig / ext) |
|---:|---|---:|---:|---:|---:|---:|---:|
| 1 | OTAC (orig) | 1 | 151.5 / 151.5 | 139.9 | 0.96× | 96.3% | 7.7% / 7.7% |
| 1 | Modified OTAC | 1 | 151.5 / 151.5 | 138.1 | 0.95× | 95.1% | 8.8% / 8.8% |
| 1 | Modified DP | 1 | 151.5 / 151.5 | 141.8 | 0.98× | 97.7% | 6.4% / 6.4% |
| 2 | OTAC (orig) | 2 | 257.7 / 257.7 | 150.2 | 1.03× | 51.7% | 41.7% / 41.7% |
| 2 | Modified OTAC | 2 | 257.7 / 257.7 | 150.4 | 1.04× | 51.8% | 41.7% / 41.7% |
| 2 | Modified DP | 2 | 257.7 / 257.7 | 154.6 | 1.06× | 53.2% | 40.0% / 40.0% |
| 3 | OTAC (orig) | 3 | 367.6 / 367.6 | 206.3 | 1.42× | 47.4% | 43.9% / 43.9% |
| 3 | Modified OTAC | 3 | 367.6 / 367.6 | 192.0 | 1.32× | 44.1% | 47.8% / 47.8% |
| 3 | Modified DP | 3 | 367.6 / 367.6 | 194.3 | 1.34× | 44.6% | 47.1% / 47.1% |
| 4 | OTAC (orig) | 4 | 465.1 / 464.6 | 260.0 | 1.79× | 44.8% | 44.1% / 44.0% |
| 4 | Modified OTAC | 4 | 464.6 / 464.6 | 255.0 | 1.76× | 43.9% | 45.1% / 45.1% |
| 4 | Modified DP | 4 | 464.6 / 464.6 | 254.1 | 1.75× | 43.7% | 45.3% / 45.3% |
| 5 | OTAC (orig) | 5 | 627.6 / 485.2 | 163.5 | 1.13× | 22.5% | 73.9% / 66.3% |
| 5 | Modified OTAC | 5 | 563.3 / 563.3 | 142.3 | 0.98× | 19.6% | 74.7% / 74.7% |
| 5 | Modified DP | 5 | 588.9 / 588.9 | 157.8 | 1.09× | 21.7% | 73.2% / 73.2% |
| 6 | OTAC (orig) | 6 | 697.7 / 632.6 | 243.9 | 1.68× | 28.0% | 65.0% / 61.4% |
| 6 | Modified OTAC | 5 | 563.3 / 563.3 | 146.1 | 1.01× | 20.1% | 74.1% / 74.1% |
| 6 | Modified DP | 6 | 663.1 / 663.1 | 215.8 | 1.49× | 24.8% | 67.5% / 67.5% |
| 7 | OTAC (orig) | 7 | 885.0 / 642.8 | 217.7 | 1.50× | 21.4% | 75.4% / 66.1% |
| 7 | Modified OTAC | 5 | 563.3 / 563.3 | 143.5 | 0.99× | 19.8% | 74.5% / 74.5% |
| 7 | Modified DP | 7 | 685.9 / 685.9 | 228.6 | 1.57× | 22.5% | 66.7% / 66.7% |
| 8 | OTAC (orig) | 8 | 1082.3 / 782.3 | 304.0 | 2.09× | 26.2% | 71.9% / 61.1% |
| 8 | Modified OTAC | 5 | 563.3 / 563.3 | 145.0 | 1.00× | 20.0% | 74.3% / 74.3% |
| 8 | Modified DP | 8 | 782.3 / 782.3 | 305.8 | 2.11× | 26.3% | 60.9% / 60.9% |

Key takeaways from this comparison against the paper:
- **Physical cores vs. SMT (`R=1..4` vs. `R=5..8`)**: Efficiency stays around 44–53% across `R=2..4` (physical cores) and peaks at 1.79× speedup on 4 physical cores, then drops sharply to ~20–28% efficiency once threads spill onto SMT siblings (`R≥5`), with `R=5` dipping to ~1.0–1.1× due to contention on the shared physical core.
- **Why the simulated-vs-measured gap is larger than the paper's 7%**: The paper ran a much heavier DVB-S2 chain (~4,861 µs bottleneck stage, coarse tasks) on dedicated dual 18-core Xeon server cores without SMT oversubscription, where cache/synchronization overhead was small (~7%). On this 4-core/8-thread Windows laptop with short synthetic stages, bounded-queue synchronization, Windows thread scheduling, and SMT sharing dominate once stages are split across multiple threads.

## Extension optimality result

The final calibration parameters were applied to 1,000 random chains with N=1..25 and R=1..8:

- 677 cases (67.7%): Modified OTAC matched Modified DP's period and resource objective.
- 2 cases (0.2%): same period but excess resources.
- 321 cases (32.1%): Modified OTAC had a longer period.
- Mean period penalty among suboptimal cases: 17.6%; median 17.6%; 95th percentile 36.8%; maximum 55.1%.
- No invalid schedules were returned.

This supports the proposed research insight: OTAC's original optimality guarantee does not automatically carry over to the nonlinear SMT/overhead model. Modified DP remains the oracle for that model, while Modified OTAC is a faster heuristic.

## Files and reproduction commands

- Source: `src/`, headers: `include/`, scheduler checks: `tests/test_schedulers.cpp`.
- Main data: `results/` CSV files.
- Figures: `results/plots/`.
- New diagnostic figures: `fig_prediction_ratio.png` and `fig_calibration_variability.png`, alongside the updated `fig_real_and_extension.png`, `fig_extension_optimality.png`, `fig_dvbs2_aff3ct.png`, and `fig_dvbs2_equal_frames.png`.
- Plot commands: `python scripts\plot_paper_results.py`, `python scripts\plot_extension_and_real.py`, and `python scripts\plot_aff3ct_dvbs2.py`.
- Calibration repeat utility: `build/run_calibration_repeats.exe`.
- Build all programs: `powershell -ExecutionPolicy Bypass -File .\build.ps1`.

## Limitations

- The original streaming-runtime benchmark uses synthetic kernels. The new AFF3CT/StreamPU measurements exercise real DVB-S2 signal-processing tasks, but use a file-based AWGN channel rather than live radio hardware.
- Calibration is machine- and load-dependent; overhead estimates vary more than α across repeated runs.
- The extension cost model improves aggregate prediction only modestly and still has large per-budget errors. Modified OTAC also leaves throughput unused on this chain compared with the DP oracle.
- Mann–Whitney results are based on ten samples per method in one session and should be treated as exploratory rather than broad hardware evidence.
- The scheduler timing and throughput results are specific to this Windows laptop; the paper used a dual 18-core Xeon server.
