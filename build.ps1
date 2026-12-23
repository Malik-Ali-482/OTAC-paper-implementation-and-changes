$ErrorActionPreference = "Stop"

New-Item -ItemType Directory -Force -Path build | Out-Null
New-Item -ItemType Directory -Force -Path results | Out-Null

$cxx = "g++"
$flags = @("-O3", "-std=c++17", "-Wall", "-Wextra", "-static", "-Iinclude")

Write-Host "1) Building test_schedulers..."
& $cxx @flags src/benchmarks.cpp src/schedulers.cpp tests/test_schedulers.cpp -o build/test_schedulers.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "2) Building run_experiments (Phase 2 paper reproductions)..."
& $cxx @flags src/benchmarks.cpp src/schedulers.cpp src/run_experiments.cpp -o build/run_experiments.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "3) Building run_real_and_ext (Phase 3 & 4 hardware pipeline + extension)..."
& $cxx @flags src/benchmarks.cpp src/schedulers.cpp src/pipeline.cpp src/extension.cpp src/run_real_and_ext.cpp -o build/run_real_and_ext.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "4) Building run_calibration_repeats..."
& $cxx @flags src/benchmarks.cpp src/schedulers.cpp src/pipeline.cpp src/run_calibration_repeats.cpp -o build/run_calibration_repeats.exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "All targets built successfully!"
