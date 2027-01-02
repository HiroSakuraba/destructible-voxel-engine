#!/usr/bin/env bash
# Fast local feedback before running a whole-engine sanitizer build.
set -euo pipefail
cd "$(dirname "$0")/.."

tests=(
    dve_worker_safety_tests
    dve_voxel_concurrency_tests
    dve_midi_input_session_tests
    dve_midi_output_session_tests
    dve_audio_critique_fixes_tests
    dve_audio_edit_tests
    dve_audio_production_tests
    dve_physics_contact_sink_tests
    dve_region_streaming_runtime_contract_tests
    dve_region_game_damage_host_contract_tests
    dve_tests
)

run_checks() {
    local preset=$1
    cmake --preset "$preset" -DCMAKE_CXX_COMPILER="${CXX:-clang++}" \
        -DDVE_BUILD_TESTS=ON -DDVE_BUILD_AUDIO_SYNTH=ON -DDVE_FETCH_SNDFILE=OFF \
        -DDVE_EXPERIMENTAL_REGION_INDEX=ON
    cmake --build --preset "$preset" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}" --target "${tests[@]}"
    local IFS='|'
    ctest --preset "$preset" --no-tests=error --timeout 300 -R "^(${tests[*]})$"
}

analyze() {
    # `all` configures linux-clang-asan before this runs. That preset exports
    # compile_commands.json; linux-clang-debug is never configured by this script.
    local build_dir=out/build/linux-clang-asan
    if [[ ! -f "$build_dir/compile_commands.json" ]]; then
        echo "clang-tidy needs $build_dir/compile_commands.json; run the memory checks first." >&2
        exit 1
    fi
    # Padding is a layout recommendation. The audio ring intentionally separates
    # its producer and consumer counters on different cache lines.
    "${CLANG_TIDY:-clang-tidy}" -p "$build_dir" \
        --checks='-*,bugprone-*,concurrency-*,clang-analyzer-*,-clang-analyzer-optin.performance.Padding,cppcoreguidelines-pro-bounds-*' \
        --header-filter='.*include/dve/.*' \
        src/job_system.cpp src/editor_tasks.cpp src/voxel_object.cpp src/brick.cpp \
        src/derived_jobs.cpp src/dvox.cpp src/audio/audio_asset.cpp \
        src/audio/midi_input_session.cpp src/audio/midi_output_session.cpp \
        src/audio/audio_recorder.cpp
}

case "${1:-all}" in
    memory) run_checks linux-clang-asan ;;
    threads) run_checks linux-clang-tsan ;;
    all)
        run_checks linux-clang-asan
        run_checks linux-clang-tsan
        analyze
        ;;
    *) echo "Usage: bash scripts/check_cpp_safety.sh [all|memory|threads]" >&2; exit 2 ;;
esac
