#!/bin/sh
set -eu

# Un build optimisé avec symboles conserve des performances représentatives.
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cmake -S "$project_dir" -B "$project_dir/build/relwithdebinfo" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "$project_dir/build/relwithdebinfo" --config RelWithDebInfo
exec "$project_dir/build/relwithdebinfo/vulkan_starter" "$@"
