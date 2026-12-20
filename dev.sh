#!/bin/sh
set -eu

# Un répertoire dédié évite de mélanger les configurations Debug et Release.
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cmake -S "$project_dir" -B "$project_dir/build/debug" -DCMAKE_BUILD_TYPE=Debug
cmake --build "$project_dir/build/debug" --config Debug
exec "$project_dir/build/debug/vulkan_starter" "$@"
