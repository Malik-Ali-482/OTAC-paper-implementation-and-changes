"""Generate a research-paper-style Word (.docx) report for the PDC project."""

from pathlib import Path
import pandas as pd
from docx import Document
from docx.shared import Inches, Pt, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.oxml import OxmlElement, parse_xml
from docx.oxml.ns import nsdecls, qn


ROOT = Path(__file__).resolve().parent.parent
RESULTS = ROOT / "results"
PLOTS = RESULTS / "plots"
OUT_DOCX = RESULTS / "PDC_Project_Report.docx"

NAVY = RGBColor(0x16, 0x2B, 0x4D)
TEXT = RGBColor(0x1E, 0x29, 0x3B)
MUTED = RGBColor(0x52, 0x60, 0x71)


def set_cell_shading(cell, hex_color: str) -> None:
    shading = parse_xml(f'<w:shd {nsdecls("w")} w:fill="{hex_color}"/>')
    cell._tc.get_or_add_tcPr().append(shading)


def set_cell_margins(cell, top=70, bottom=70, left=100, right=100) -> None:
    tcPr = cell._tc.get_or_add_tcPr()
    tcMar = OxmlElement("w:tcMar")
    for side, val in [("top", top), ("bottom", bottom), ("left", left), ("right", right)]:
        node = OxmlElement(f"w:{side}")
        node.set(qn("w:w"), str(val))
        node.set(qn("w:type"), "dxa")
        tcMar.append(node)
    tcPr.append(tcMar)


def add_styled_table(
    doc: Document,
    caption: str,
    headers: list[str],
    rows: list[list[str]],
    col_widths=None,
) -> None:
    p_cap = doc.add_paragraph()
    p_cap.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_cap.paragraph_format.space_before = Pt(8)
    p_cap.paragraph_format.space_after = Pt(3)
    rc = p_cap.add_run(caption)
    rc.bold = True
    rc.font.name = "Times New Roman"
    rc.font.size = Pt(9.5)
    rc.font.color.rgb = NAVY

    table = doc.add_table(rows=1 + len(rows), cols=len(headers))
    table.style = "Table Grid"
    table.alignment = WD_TABLE_ALIGNMENT.CENTER

    hdr_cells = table.rows[0].cells
    for idx, text in enumerate(headers):
        hdr_cells[idx].text = ""
        p = hdr_cells[idx].paragraphs[0]
        p.paragraph_format.space_before = Pt(2)
        p.paragraph_format.space_after = Pt(2)
        run = p.add_run(text)
        run.bold = True
        run.font.name = "Times New Roman"
        run.font.size = Pt(9)
        run.font.color.rgb = RGBColor(0xFF, 0xFF, 0xFF)
        set_cell_shading(hdr_cells[idx], "162B4D")
        set_cell_margins(hdr_cells[idx])

    for r_idx, row in enumerate(rows):
        cells = table.rows[r_idx + 1].cells
        bg = "F8FAFC" if r_idx % 2 == 1 else "FFFFFF"
        for c_idx, val in enumerate(row):
            cells[c_idx].text = ""
            p = cells[c_idx].paragraphs[0]
            p.paragraph_format.space_before = Pt(2)
            p.paragraph_format.space_after = Pt(2)
            run = p.add_run(str(val))
            run.font.name = "Times New Roman"
            run.font.size = Pt(8.5)
            run.font.color.rgb = TEXT
            set_cell_shading(cells[c_idx], bg)
            set_cell_margins(cells[c_idx])

    if col_widths:
        for row in table.rows:
            for i, w in enumerate(col_widths):
                row.cells[i].width = Inches(w)

    spacer = doc.add_paragraph()
    spacer.paragraph_format.space_before = Pt(0)
    spacer.paragraph_format.space_after = Pt(6)


def add_heading(doc: Document, text: str, level: int = 1) -> None:
    h = doc.add_heading(text, level=level)
    for run in h.runs:
        run.font.name = "Times New Roman"
        run.font.color.rgb = NAVY
        run.font.size = Pt(13 if level == 1 else 11)
        run.bold = True
    h.paragraph_format.space_before = Pt(12 if level == 1 else 8)
    h.paragraph_format.space_after = Pt(4)


def add_body(doc: Document, text: str, bold_prefix: str = "", justify: bool = True) -> None:
    p = doc.add_paragraph()
    if justify:
        p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(5)
    p.paragraph_format.line_spacing = 1.15
    if bold_prefix:
        r0 = p.add_run(bold_prefix)
        r0.bold = True
        r0.font.name = "Times New Roman"
        r0.font.size = Pt(10.5)
        r0.font.color.rgb = TEXT
    r = p.add_run(text)
    r.font.name = "Times New Roman"
    r.font.size = Pt(10.5)
    r.font.color.rgb = TEXT


def add_bullet(doc: Document, text: str, bold_prefix: str = "") -> None:
    p = doc.add_paragraph(style="List Bullet")
    p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    p.paragraph_format.space_before = Pt(0)
    p.paragraph_format.space_after = Pt(3)
    p.paragraph_format.line_spacing = 1.12
    if bold_prefix:
        r0 = p.add_run(bold_prefix)
        r0.bold = True
        r0.font.name = "Times New Roman"
        r0.font.size = Pt(10.5)
        r0.font.color.rgb = TEXT
    r = p.add_run(text)
    r.font.name = "Times New Roman"
    r.font.size = Pt(10.5)
    r.font.color.rgb = TEXT


def add_figure(doc: Document, img_path: Path, caption: str, width_in: float = 6.1) -> None:
    if not img_path.exists():
        add_body(doc, f"[Missing figure: {img_path.name}]")
        return
    p_img = doc.add_paragraph()
    p_img.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_img.paragraph_format.space_before = Pt(6)
    p_img.paragraph_format.space_after = Pt(2)
    p_img.add_run().add_picture(str(img_path), width=Inches(width_in))

    p_cap = doc.add_paragraph()
    p_cap.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_cap.paragraph_format.space_before = Pt(0)
    p_cap.paragraph_format.space_after = Pt(8)
    r = p_cap.add_run(caption)
    r.italic = True
    r.font.name = "Times New Roman"
    r.font.size = Pt(9)
    r.font.color.rgb = MUTED


def add_page_number_footer(section) -> None:
    footer = section.footer
    p = footer.paragraphs[0]
    p.alignment = WD_ALIGN_PARAGRAPH.RIGHT
    r1 = p.add_run("Awan, Huraira, and Ahmed — SMT- and Overhead-Aware Pipelined/Replicated SDR Scheduling   |   ")
    r1.font.name = "Times New Roman"
    r1.font.size = Pt(8.5)
    r1.font.color.rgb = MUTED
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), "PAGE")
    p._p.append(fld)


def build_report() -> None:
    doc = Document()

    normal = doc.styles["Normal"]
    normal.font.name = "Times New Roman"
    normal.font.size = Pt(10.5)

    for sec in doc.sections:
        sec.top_margin = Inches(0.8)
        sec.bottom_margin = Inches(0.8)
        sec.left_margin = Inches(0.85)
        sec.right_margin = Inches(0.85)
        add_page_number_footer(sec)

    # --- Paper Header ---
    p_tag = doc.add_paragraph()
    p_tag.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_tag.paragraph_format.space_before = Pt(4)
    p_tag.paragraph_format.space_after = Pt(4)
    r_tag = p_tag.add_run("Parallel and Distributed Computing — Research Reproduction & Extension Study")
    r_tag.italic = True
    r_tag.font.name = "Times New Roman"
    r_tag.font.size = Pt(9.5)
    r_tag.font.color.rgb = MUTED

    p_title = doc.add_paragraph()
    p_title.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_title.paragraph_format.space_after = Pt(8)
    rt = p_title.add_run(
        "Evaluating and Extending OTAC for Pipelined and Replicated SDR Task Chains "
        "Under Simultaneous Multithreading and Runtime Overheads"
    )
    rt.bold = True
    rt.font.name = "Times New Roman"
    rt.font.size = Pt(16)
    rt.font.color.rgb = NAVY

    p_auth = doc.add_paragraph()
    p_auth.alignment = WD_ALIGN_PARAGRAPH.CENTER
    p_auth.paragraph_format.space_after = Pt(10)
    ra = p_auth.add_run(
        "Malik Ali Raza Awan (231555), Hafiz Muhammad Abu Huraira (231609), and Ishfaq Ahmed (233114)"
    )
    ra.font.name = "Times New Roman"
    ra.font.size = Pt(11)
    ra.font.color.rgb = TEXT

    # --- Abstract Box ---
    abs_table = doc.add_table(rows=1, cols=1)
    abs_table.alignment = WD_TABLE_ALIGNMENT.CENTER
    cell = abs_table.rows[0].cells[0]
    cell.width = Inches(6.8)
    set_cell_shading(cell, "F1F5F9")
    set_cell_margins(cell, top=120, bottom=120, left=150, right=150)
    cell.text = ""
    pa = cell.paragraphs[0]
    pa.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    pa.paragraph_format.space_before = Pt(0)
    pa.paragraph_format.space_after = Pt(4)
    pa.paragraph_format.line_spacing = 1.12
    ra_lbl = pa.add_run("Abstract— ")
    ra_lbl.bold = True
    ra_lbl.font.name = "Times New Roman"
    ra_lbl.font.size = Pt(10)
    ra_lbl.font.color.rgb = NAVY
    ra_txt = pa.add_run(
        "Orhan et al. (JPDC 2025) introduced OTAC, an O(log(w_max · R) · N) greedy algorithm proven optimal "
        "for scheduling linear chains of stateful and stateless Software-Defined Radio (SDR) tasks using pipelined "
        "and replicated parallelism on homogeneous cores with zero synchronization cost. In this work, we first "
        "reproduce and validate OTAC, its Dynamic Programming (DP and DP+) oracles, and the Nicol, RPTm, and RBm "
        "baselines across 6,500 differential test chains, 55,000 synthetic simulation scenarios, and the DVB-S2 "
        "reception chain (including a local AFF3CT/StreamPU execution). Second, we extend the problem model to "
        "capture two practical multicore effects omitted by OTAC: Simultaneous Multithreading (SMT) contention "
        "(calibrated slowdown α = 1.3738×) and per-stage/per-replica runtime overheads (δ = 0.187 µs per stage "
        "boundary, 2.175 µs per extra replica). Using a Modified DP oracle and a Modified OTAC heuristic over 1,000 "
        "generated chains, we demonstrate that OTAC's greedy optimality guarantee does not transfer to the nonlinear "
        "SMT/overhead regime: Modified OTAC produces strictly longer periods on 321 of 1,000 chains (32.1%), with "
        "a mean period penalty of 17.6%. Finally, we evaluate all schedulers on a CPU-pinned multithreaded streaming "
        "pipeline on a 4-physical-core / 8-logical-CPU laptop across R=1..8 (240 trials), achieving up to 2.11× "
        "speedup over a single core and reducing mean prediction error for original OTAC schedules from 53.0% to 49.0%."
    )
    ra_txt.font.name = "Times New Roman"
    ra_txt.font.size = Pt(9.8)
    ra_txt.font.color.rgb = TEXT

    pk = cell.add_paragraph()
    pk.paragraph_format.space_before = Pt(2)
    pk.paragraph_format.space_after = Pt(0)
    rk_lbl = pk.add_run("Keywords: ")
    rk_lbl.bold = True
    rk_lbl.italic = True
    rk_lbl.font.name = "Times New Roman"
    rk_lbl.font.size = Pt(9.5)
    rk_lbl.font.color.rgb = NAVY
    rk_txt = pk.add_run(
        "Software-Defined Radio, Pipelined Workflow Scheduling, Stage Replication, OTAC, "
        "Simultaneous Multithreading, Dynamic Programming, DVB-S2"
    )
    rk_txt.italic = True
    rk_txt.font.name = "Times New Roman"
    rk_txt.font.size = Pt(9.5)
    rk_txt.font.color.rgb = MUTED

    doc.add_paragraph().paragraph_format.space_after = Pt(4)

    # --- 1. Introduction ---
    add_heading(doc, "1. Introduction", level=1)
    add_body(
        doc,
        "Software-Defined Radio (SDR) replaces dedicated baseband hardware with software pipelines executing on "
        "general-purpose multicore processors. Achieving real-time throughput requires partitioning a linear chain "
        "of N sequential tasks into pipeline stages and replicating stateless stages across multiple cores, while "
        "keeping stateful tasks (such as synchronization blocks) non-replicated to preserve sequential semantics. "
        "Orhan et al. [1] formalized this problem under interval mapping and proposed both an exact Dynamic "
        "Programming (DP) formulation and OTAC, a fast greedy algorithm that maximizes throughput while minimizing "
        "core usage in O(log(w_max · R) · N) time."
    )
    add_body(
        doc,
        "While Orhan et al. proved OTAC's optimality and validated it on a dual 18-core Intel Xeon server, their "
        "analytical model relies on two idealizing assumptions: (i) all R execution resources are strictly homogeneous "
        "and interference-free, and (ii) inter-stage handoff and replica fan-out/fan-in incur zero runtime overhead. "
        "On commodity processors with Simultaneous Multithreading (SMT) and smaller core counts, logical CPUs share "
        "physical execution units, and fine-grained stage splitting introduces measurable synchronization overhead. "
        "In this paper, we build directly upon Orhan et al. [1] with three contributions:"
    )
    add_bullet(
        doc,
        "We implement DP, DP+, OTAC, Nicol, RPTm, and RBm from scratch in C++, verify exact equivalence on the "
        "paper's toy and DVB-S2 examples plus 6,500 random chains, and reproduce the 55,000-scenario simulation, "
        "runtime scaling, and AFF3CT/StreamPU DVB-S2 execution.",
        "Independent Reproduction and Edge-Case Hardening: ",
    )
    add_bullet(
        doc,
        "We formulate a calibrated cost model incorporating SMT slowdown (α), stage-boundary handoff overhead (δ), "
        "and per-replica coordination cost, and design Modified DP and Modified OTAC schedulers.",
        "SMT- and Overhead-Aware Scheduling Model: ",
    )
    add_bullet(
        doc,
        "We show empirically that greedy maximal-packing loses optimality under nonlinear SMT/overhead costs "
        "(32.1% suboptimal cases against Modified DP) and measure speedup, parallel efficiency, and simulation-vs-measured "
        "gaps on a CPU-pinned Windows streaming runtime.",
        "Optimality Breakdown and Hardware Evaluation: ",
    )

    # --- 2. Background and Problem Formulation ---
    add_heading(doc, "2. Background and Problem Formulation", level=1)
    add_body(
        doc,
        "Following [1], an SDR chain T = {τ_1, ..., τ_N} consists of N tasks with weights w_i, partitioned into "
        "stateful tasks T_F and stateless tasks T_L. An interval-mapped schedule partitions T into k contiguous "
        "stages s_1, ..., s_k with resource allocations r_1, ..., r_k satisfying Σ r_i ≤ R. A stage containing any "
        "stateful task receives weight w(s_i, r_i) = Σ_{τ ∈ s_i} w_τ (for r_i ≥ 1), whereas a purely stateless stage "
        "replicated across r_i cores has ideal weight w(s_i, r_i) = (1 / r_i) Σ_{τ ∈ s_i} w_τ. The schedule period "
        "is P(s, r) = max_i w(s_i, r_i), and throughput is T = B / P."
    )
    add_body(
        doc,
        "During validation of OTAC's binary search (Algorithm 2 in [1]), we observed that an absolute stopping "
        "criterion (P_max - P_min ≥ 1/R) can terminate prematurely or misbehave when task weights are very small "
        "positive floats. We replaced this with a scale-relative tolerance, which resolved the edge case across "
        "all synthetic stress tests."
    )

    # --- 3. Extension: SMT- and Overhead-Aware Scheduling ---
    add_heading(doc, "3. SMT- and Overhead-Aware Extension", level=1)
    add_body(
        doc,
        "To model realistic multicore execution on a 4-physical-core / 8-logical-CPU processor, we extend the "
        "ideal stage-weight equation with two hardware-calibrated terms. First, when total allocated threads R' "
        "exceeds the physical core count C_phys = 4, threads co-scheduled onto SMT siblings experience a calibrated "
        "throughput slowdown factor α > 1. Second, each pipeline stage boundary introduces a bounded-queue handoff "
        "overhead δ, and each additional replica in a stateless stage (r_i > 1) adds a replication coordination "
        "overhead γ. Under this nonlinear model:"
    )
    add_bullet(
        doc,
        "w_ext(s_i, r_i) = α_eff · (Σ w_τ / r_eff) + γ · (r_i - 1) + δ_stage, where α_eff reflects SMT sharing "
        "when R' > C_phys and r_eff = 1 for stateful stages or r_i for stateless stages.",
        "Extended Stage Cost: ",
    )
    add_bullet(
        doc,
        "We adapt the DP recurrence (Modified DP) to evaluate w_ext under the total active-resource count so it "
        "remains an exact oracle for the extended cost model, and adapt OTAC's PROBE/SOLVE loop (Modified OTAC) "
        "to test whether greedy maximal-packing preserves optimality.",
        "Modified DP vs. Modified OTAC: ",
    )

    # --- 4. Experimental Methodology ---
    add_heading(doc, "4. Experimental Methodology", level=1)
    add_body(
        doc,
        "All schedulers and the streaming runtime were implemented in C++ and built with build.ps1. Correctness "
        "was verified across five automated gates in tests/test_schedulers.cpp (recorded in results/validation_test.log): "
        "(1) Fig. 1 toy chains at R=3 and R=6; (2) the DVB-S2 chain at R=18; (3) 1,500 structured differential chains; "
        "(4) 5,000 additional random chains; and (5) explicit edge cases (large stateful tasks, R > N, and tiny weights). "
        "All 6,500 differential/random chains produced exact period and resource matches across DP, DP+, and OTAC."
    )
    add_body(
        doc,
        "For real-hardware evaluation on our 4-physical-core / 8-logical-CPU Windows laptop, we built a bounded-queue "
        "multithreaded streaming runtime with explicit Windows thread-affinity pinning and per-frame checksum "
        "verification. Calibrating synthetic compute kernels (4.4065 ns/iteration) yielded α = 1.3738×, stage handoff "
        "overhead δ = 0.187 µs/boundary, replication overhead γ = 2.175 µs/extra replica, and a one-core baseline "
        "throughput of 145.2 frames/s (mean over 10 trials). Three independent repeat calibrations produced "
        "α = 1.415–1.472×, δ = 0.386–2.402 µs, and γ = 3.996–6.143 µs, highlighting the sensitivity of microsecond-scale "
        "overhead estimates to laptop thermal and OS load conditions."
    )

    # --- 5. Results and Discussion ---
    add_heading(doc, "5. Results and Discussion", level=1)

    add_heading(doc, "5.1 Reproduction of Paper Scaling and Simulation Results", level=2)
    add_body(
        doc,
        "Table I and Fig. 1 summarize scheduler execution time over 30 trials per chain length N (R=128, SR=0.2). "
        "Standard DP (O(N²R²)) reaches 64.7 ms at N=64, while DP+ extends feasibility to N=512 (16.2 ms) and OTAC "
        "remains under 0.5 ms at N=4,096, confirming the four-order-of-magnitude scalability advantage reported in [1]."
    )
    add_styled_table(
        doc,
        "Table I: Median scheduler execution time (ms) across chain lengths N (R=128, SR=0.2).",
        ["Scheduler", "N = 64", "N = 512", "N = 4,096"],
        [
            ["OTAC", "0.059", "—", "0.485"],
            ["Nicol", "—", "—", "0.418"],
            ["DP+", "—", "16.200", "—"],
            ["DP", "64.700", "—", "—"],
        ],
        col_widths=[1.8, 1.6, 1.6, 1.6],
    )
    add_figure(doc, PLOTS / "fig3_exec_time.png", "Figure 1: Scheduler execution time as a function of chain length N (R=128, SR=0.2).")

    add_body(
        doc,
        "Across the 55,000-scenario sweep (1,000 20-task chains × 11 stateless ratios × 5 resource budgets; Table II "
        "and Figs. 2–4), OTAC achieved 100.0% optimal schedules with zero excess resources. Nicol achieved 55.6% "
        "optimal schedules (failing whenever replication is needed, e.g., SR=1.0), while RPTm and RBm achieved "
        "only 17.8% and 14.3% optimal schedules, frequently wasting cores or suffering suboptimal bottleneck periods."
    )
    add_styled_table(
        doc,
        "Table II: Schedule quality across 55,000 synthetic scenarios compared against OTAC.",
        ["Scheduler", "Optimal", "Excess Resources", "Suboptimal"],
        [
            ["OTAC", "55,000 (100.0%)", "0 (0.0%)", "0 (0.0%)"],
            ["Nicol", "30,597 (55.6%)", "2,278 (4.1%)", "22,125 (40.2%)"],
            ["RPTm", "9,805 (17.8%)", "22,032 (40.1%)", "23,163 (42.1%)"],
            ["RBm", "7,849 (14.3%)", "20,320 (36.9%)", "26,831 (48.8%)"],
        ],
        col_widths=[1.4, 1.8, 1.8, 1.8],
    )
    add_figure(doc, PLOTS / "fig4_sim_quality.png", "Figure 2: Schedule quality distribution across R={5,10,15,20,25} and SR=0.0..1.0.")
    add_figure(doc, PLOTS / "fig5_resources_r20.png", "Figure 3: Resource allocation histograms at R=20 for SR=0.5 and SR=0.9.")
    add_figure(doc, PLOTS / "fig6_throughput_fps.png", "Figure 4: OTAC throughput (FPS) and throughput losses of baselines at R=10 and R=20.")

    add_body(
        doc,
        "On the simulated 19-task DVB-S2 chain (Fig. 5), OTAC and DP both matched the paper's R=18 benchmark "
        "(4,861 µs period, 46.84 Mb/s, stages (4,1,5,7,2), resources (1,1,1,14,1)). We further compiled and "
        "executed the real AFF3CT/StreamPU DVB-S2 receiver (AFF3CT v4.0.0, StreamPU v1.8.0, file-based AWGN channel "
        "at Eb/N0 ~ 4 dB). Across three runs per budget with F=8 (4,504 decoded frames/run; Table III and Fig. 6), "
        "OTAC achieved median throughputs reported directly from results/dvbs2_aff3ct_runs.csv."
    )

    df_aff = pd.read_csv(RESULTS / "dvbs2_aff3ct_runs.csv")
    aff_rows = []
    for r_val, grp in df_aff.groupby("R"):
        runs_str = ", ".join(f"{x:.3f}" for x in grp["throughput_Mbps"].tolist())
        med_val = grp["throughput_Mbps"].median()
        ber_val = grp["BER"].iloc[0]
        fer_val = grp["FER"].iloc[0]
        aff_rows.append([
            f"R = {int(r_val)}",
            str(int(grp["frames"].iloc[0])),
            runs_str,
            f"{med_val:.3f}",
            f"{ber_val:.2e} / {fer_val:.2e}",
        ])
    add_styled_table(
        doc,
        "Table III: AFF3CT/StreamPU DVB-S2 receiver throughput for OTAC (F=8, 3 runs per budget).",
        ["Budget", "Frames", "Run Throughputs (Mb/s)", "Median (Mb/s)", "BER / FER"],
        aff_rows,
        col_widths=[0.9, 0.8, 2.2, 1.3, 1.6],
    )
    add_figure(doc, PLOTS / "fig7_dvbs2_sim.png", "Figure 5: Simulated DVB-S2 throughput across resource budgets R.")
    add_figure(doc, PLOTS / "fig_dvbs2_aff3ct.png", "Figure 6: Measured AFF3CT/StreamPU DVB-S2 receiver throughput for OTAC at R=4 and R=8.")

    add_body(
        doc,
        "Initial GNU Radio-style (GR) baseline runs with --rad-rx-no-loop exhausted finite input files unevenly "
        "(1,128 frames at R=4 and 568 at R=8 vs. 4,504 for OTAC), making raw throughputs non-comparable. "
        "To resolve this mismatch, we conducted a controlled equal-frame follow-up (F=1, input lengths scaled so "
        "each scheduler decoded 435–436 frames; Table IV and Fig. 7 from results/dvbs2_equal_frames.csv). "
        "OTAC outperformed GR by 2.95× at R=4 (4.313 vs. 1.464 Mb/s) and 9.96× at R=8 (5.759 vs. 0.578 Mb/s). "
        "As an exploratory single-run-per-setting comparison with length-scaled finite IQ inputs, this suggests "
        "substantially higher scheduling efficiency for OTAC on this setup, while motivating repeated interleaved "
        "trials for formal statistical ranking."
    )
    df_eq = pd.read_csv(RESULTS / "dvbs2_equal_frames.csv")
    eq_rows = []
    for _, r in df_eq.iterrows():
        eq_rows.append([
            str(r["scheduler"]),
            str(int(r["R"])),
            str(int(r["input_file_frames"])),
            str(int(r["decoded_frames"])),
            f"{r['BER']:.6f} / {r['FER']:.4f}",
            f"{r['throughput_Mbps']:.3f}",
        ])
    add_styled_table(
        doc,
        "Table IV: Controlled equal-frame OTAC vs. GR comparison on AFF3CT/StreamPU DVB-S2 (F=1).",
        ["Scheduler", "R", "Input Frames", "Decoded Frames", "BER / FER", "Throughput (Mb/s)"],
        eq_rows,
        col_widths=[0.9, 0.5, 1.1, 1.15, 1.7, 1.45],
    )
    add_figure(doc, PLOTS / "fig_dvbs2_equal_frames.png", "Figure 7: Equal-frame OTAC vs. GR throughput comparison on AFF3CT/StreamPU DVB-S2 (F=1).")

    add_heading(doc, "5.2 Optimality Breakdown Under SMT and Overhead", level=2)
    add_body(
        doc,
        "To test whether OTAC's optimality proof extends to our calibrated SMT/overhead model, we evaluated "
        "Modified OTAC against the Modified DP oracle across 1,000 random chains (N=1..25, R=1..8; Figs. 8–9). "
        "Modified OTAC matched Modified DP on 677 chains (67.7%) and used excess resources on 2 chains (0.2%), "
        "but produced a strictly longer period on 321 chains (32.1%). Among suboptimal cases, the mean period "
        "penalty was 17.6% (median 17.6%, 95th percentile 36.8%, maximum 55.1%). Because SMT slowdown and "
        "replication overhead couple stage resource choices non-linearly across the global budget R', local "
        "greedy maximal-packing no longer guarantees global optimality."
    )
    add_figure(doc, PLOTS / "fig_calibration_variability.png", "Figure 8: Variability of calibrated α, stage overhead, and replica overhead across sessions.")
    add_figure(doc, PLOTS / "fig_extension_optimality.png", "Figure 9: Modified OTAC period penalty relative to Modified DP across 1,000 chains.")

    add_heading(doc, "5.3 Real Pinned Pipeline: Speedup, Efficiency, and Prediction Gap", level=2)
    add_body(
        doc,
        "Table V and Figs. 10–11 present the measured throughput, speedup, parallel efficiency (Speedup / R'), "
        "and simulated-vs-measured gap across R=1..8 (10 interleaved trials per configuration, all 240 trials "
        "passing affinity and checksum checks)."
    )

    df = pd.read_csv(RESULTS / "real_pipeline_bench.csv")
    g = (
        df.groupby(["R", "algo"])
        .agg(
            R_used=("R_used", "first"),
            sim_orig=("sim_orig_fps", "mean"),
            sim_ext=("sim_ext_fps", "mean"),
            meas=("measured_fps", "mean"),
            speedup=("speedup", "mean"),
            eff=("efficiency_pct", "mean"),
            gap_orig=("gap_orig_pct", "mean"),
            gap_ext=("gap_ext_pct", "mean"),
        )
        .reset_index()
    )
    algo_names = {"OTAC_orig": "OTAC (orig)", "OTAC_ext": "Modified OTAC", "DP_ext": "Modified DP"}
    bench_rows = []
    for _, r in g.iterrows():
        bench_rows.append([
            str(int(r["R"])),
            algo_names.get(r["algo"], r["algo"]),
            str(int(r["R_used"])),
            f"{r['sim_orig']:.1f} / {r['sim_ext']:.1f}",
            f"{r['meas']:.1f}",
            f"{r['speedup']:.2f}×",
            f"{r['eff']:.1f}%",
            f"{r['gap_orig']:.1f}% / {r['gap_ext']:.1f}%",
        ])

    add_styled_table(
        doc,
        "Table V: Real pinned streaming pipeline performance across R=1..8 (mean over 10 trials; 1-core baseline = 145.2 fps).",
        ["R", "Scheduler", "R'", "Sim (orig/ext)", "Measured", "Speedup", "Efficiency", "Gap (orig/ext)"],
        bench_rows,
        col_widths=[0.4, 1.25, 0.4, 1.15, 0.85, 0.75, 0.85, 1.15],
    )
    add_figure(doc, PLOTS / "fig_real_and_extension.png", "Figure 10: Measured vs. simulated throughput across R=1..8 on the 4-core/8-thread laptop.")
    add_figure(doc, PLOTS / "fig_prediction_ratio.png", "Figure 11: Ratio of measured to simulated throughput across R=1..8.")

    add_body(
        doc,
        "Two clear regimes emerge. On physical cores (R=2..4), parallel efficiency stays at 43.7–53.2%, reaching "
        "1.79× speedup at R=4. Once allocation crosses into SMT siblings (R≥5), efficiency drops to 19.6–28.0%, "
        "with R=5 dipping to ~1.0–1.1× due to contention on the shared physical core. At R=8, Original OTAC and "
        "Modified DP achieve statistically indistinguishable throughput (~304.0 vs. 305.8 frames/s, ~2.1× speedup; "
        "two-sided Mann–Whitney U p = 0.9698), while Modified OTAC caps allocation at R'=5 and achieves only "
        "145.0 frames/s (p = 0.0002). Incorporating the SMT/overhead model reduced mean absolute prediction error "
        "for Original OTAC schedules from 53.0% to 49.0% (e.g., from 71.9% to 61.1% at R=8)."
    )

    add_heading(doc, "5.4 Comparison with Orhan et al. (2025)", level=2)
    add_styled_table(
        doc,
        "Table VI: Architectural and empirical comparison between Orhan et al. [1] and this study.",
        ["Dimension", "Orhan et al. (JPDC 2025) [1]", "This Study (Laptop + Extension)"],
        [
            ["Platform", "Dual 18-core Intel Xeon Gold 6240 (36 cores)", "4-physical-core / 8-logical-CPU Windows laptop"],
            ["Evaluated Chains", "Synthetic 20-task chains + DVB-S2 (4,861 µs)", "Synthetic SDR chain + AFF3CT/StreamPU DVB-S2"],
            ["Peak Speedup", "~7× over pipelining-only (Nicol) at R=18", "2.11× (Modified DP) / 2.09× (OTAC) at R=8"],
            ["Sim-vs-Measured Gap", "~7% at R=18 (47.17 vs. 43.86 Mb/s)", "49.0% (ext) / 53.0% (orig) mean across R=1..8"],
            ["Primary Divergence", "Cache/sync overhead on large frames", "SMT contention (R≥5) + Windows queue/thread overhead"],
        ],
        col_widths=[1.45, 2.65, 2.7],
    )

    # --- 6. Threats to Validity and Limitations ---
    add_heading(doc, "6. Threats to Validity and Limitations", level=1)
    add_bullet(
        doc,
        "The pinned R=1..8 sweep exercises synthetic compute kernels rather than live radio hardware, and the "
        "AFF3CT/StreamPU DVB-S2 runs use a pre-generated AWGN file rather than an over-the-air SDR front end.",
        "Synthetic and File-Based Workloads: ",
    )
    add_bullet(
        doc,
        "Microsecond-scale stage and replica overheads are sensitive to Windows background activity and thermal "
        "throttling, as shown by the spread across repeat calibration sessions.",
        "Calibration Sensitivity: ",
    )
    add_bullet(
        doc,
        "The Mann–Whitney U tests at R=8 are based on 10 trials per configuration in a single laptop session, and "
        "the equal-frame F=1 OTAC vs. GR DVB-S2 comparison used one run per setting with length-scaled finite IQ "
        "inputs; both should be treated as exploratory rather than broad hardware rankings.",
        "Statistical Power and Exploratory Scope: ",
    )

    # --- 7. Conclusion ---
    add_heading(doc, "7. Conclusion and Future Work", level=1)
    add_body(
        doc,
        "We successfully reproduced the OTAC, DP, DP+, Nicol, RPTm, and RBm schedulers from Orhan et al. [1], "
        "confirming 100% optimality of OTAC across 6,500 differential chains and 55,000 simulation scenarios under "
        "ideal homogeneous assumptions. By extending the model with calibrated SMT slowdown and synchronization "
        "overheads, we demonstrated that OTAC's greedy optimality guarantee breaks down on 32.1% of test chains "
        "(17.6% mean period penalty), establishing Modified DP as a necessary oracle under hardware contention. "
        "Future work includes designing a contention-aware greedy heuristic that bounds the SMT optimality gap "
        "and evaluating Modified DP directly inside StreamPU on larger NUMA/SMT servers."
    )

    # --- References ---
    add_heading(doc, "References", level=1)
    refs = [
        "[1] D. Orhan, L. Lima Pilla, D. Barthou, A. Cassagne, O. Aumage, R. Tajan, C. Jégo, and C. Leroux, "
        "\"Optimal scheduling algorithms for software-defined radio pipelined and replicated task chains on "
        "multicore architectures,\" Journal of Parallel and Distributed Computing, vol. 204, p. 105106, 2025.",
        "[2] A. Cassagne, R. Tajan, O. Aumage, D. Barthou, C. Leroux, and C. Jégo, \"StreamPU: A DSEL for high "
        "throughput and low latency software-defined radio on multicore CPUs,\" Concurrency and Computation: "
        "Practice and Experience, vol. 35, no. 23, p. e7820, 2023.",
        "[3] A. Cassagne, M. Léonardon, R. Tajan, and C. Leroux, \"DVB-S2 SDR transceiver (AFF3CT),\" "
        "https://github.com/aff3ct/dvbs2, 2023.",
        "[4] D. Nicol, \"Rectilinear partitioning of irregular data parallel computations,\" Journal of Parallel "
        "and Distributed Computing, vol. 23, no. 2, pp. 119–134, 1994.",
        "[5] A. Pınar and C. Aykanat, \"Fast optimal load balancing algorithms for 1D partitioning,\" Journal of "
        "Parallel and Distributed Computing, vol. 64, no. 8, pp. 974–996, 2004.",
        "[6] A. Benoit, Ü. V. Çatalyürek, Y. Robert, and E. Saule, \"A survey of pipelined workflow scheduling: "
        "Models and algorithms,\" ACM Computing Surveys, vol. 45, no. 4, 2013.",
    ]
    for ref in refs:
        p = doc.add_paragraph()
        p.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
        p.paragraph_format.space_before = Pt(0)
        p.paragraph_format.space_after = Pt(3)
        p.paragraph_format.left_indent = Inches(0.25)
        p.paragraph_format.first_line_indent = Inches(-0.25)
        r = p.add_run(ref)
        r.font.name = "Times New Roman"
        r.font.size = Pt(9.5)
        r.font.color.rgb = TEXT

    doc.save(OUT_DOCX)
    print(f"Saved research-paper Word report to {OUT_DOCX}")


if __name__ == "__main__":
    build_report()
