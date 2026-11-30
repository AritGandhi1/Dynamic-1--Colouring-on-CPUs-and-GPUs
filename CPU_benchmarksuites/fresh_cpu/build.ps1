param([switch]$ComparatorOnly)
$ErrorActionPreference = 'Stop'
$bin = 'results/fresh_cpu/bin'
New-Item -Force -ItemType Directory $bin | Out-Null
function Build-Dyncolor($name, $source, $flags) {
    & g++ -std=c++17 -O2 -march=native -Iinclude @flags $source -o "$bin/$name.exe" -lpsapi
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed for $name" }
}
if (-not $ComparatorOnly) {
    foreach ($name in 'tests','tests_fast') {
        Build-Dyncolor $name "CPU_benchmarksuites/tests/$name.cpp" @()
    }
    foreach ($name in 'bench','stream_bench','adversary_bench') {
        Build-Dyncolor $name "src/$name.cpp" @()
    }
    Build-Dyncolor prof 'src/bench.cpp' @('-DDC_PROFILE')
    Build-Dyncolor clash 'src/bench.cpp' @('-DDC_CLASH_TIMER')
    Build-Dyncolor shift 'src/bench.cpp' @('-DFM_SHIFT')
    Build-Dyncolor load35 'src/bench.cpp' @('-DDC_FLAT_LOAD=35','-DDC_FAST_LOAD=35')
    Build-Dyncolor stream_clash 'src/stream_bench.cpp' @('-DDC_CLASH_TIMER')
}
Build-Dyncolor gpu_cpu 'GPU_benchmarksuites/gpu_bench.cu' @('-fopenmp','-x','c++')
