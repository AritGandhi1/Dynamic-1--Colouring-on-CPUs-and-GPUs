# Shared locations for the CPU shell runners. Explicit arguments use the caller's working directory.
suite_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd) || return 1
bin_dir="$suite_dir/bin"
results_dir="$suite_dir/../results"
data_dir="$suite_dir/../../data"
