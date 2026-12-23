#include "pipeline.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>

int main() {
    std::filesystem::create_directories("results");
    std::ofstream out("results/calibration_repeats.csv");
    out << "run,physical_cores,logical_cores,ns_per_iter,ht_slowdown_alpha,stage_overhead_us,rep_overhead_us\n";
    out << std::setprecision(9);

    for (int run = 0; run < 3; ++run) {
        const pdc::CpuTopology topo = pdc::detect_cpu_topology();
        const pdc::CalibrationParams cal = pdc::calibrate_machine(50, 7);
        out << run << "," << topo.physical_cores << "," << topo.logical_cores << ","
            << cal.ns_per_iter << "," << cal.ht_slowdown_alpha << ","
            << cal.stage_overhead_us << "," << cal.rep_overhead_us << "\n";
        out.flush();
        std::cout << "Calibration " << (run + 1) << "/3: alpha=" << cal.ht_slowdown_alpha
                  << " stage_overhead_us=" << cal.stage_overhead_us
                  << " rep_overhead_us=" << cal.rep_overhead_us << "\n";
    }
    std::cout << "Saved results/calibration_repeats.csv\n";
}
