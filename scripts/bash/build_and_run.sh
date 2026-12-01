#!/usr/bin/env bash

set -euo pipefail

FLAVOR="tlm"
TRACE="0"
CONFIGURATION="Release"

usage() {
    cat <<'EOF'
Usage: build_and_run.sh [--flavor tlm|rtl] [--trace 0|1|2|3] [--configuration Release|Debug]
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --flavor)
            FLAVOR="${2:-}"
            shift 2
            ;;
        --trace)
            TRACE="${2:-}"
            shift 2
            ;;
        --configuration)
            CONFIGURATION="${2:-}"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown argument: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

if [[ "$FLAVOR" != "tlm" && "$FLAVOR" != "rtl" ]]; then
    echo "--flavor must be tlm or rtl" >&2
    exit 2
fi
if [[ "$TRACE" != "0" && "$TRACE" != "1" && "$TRACE" != "2" && "$TRACE" != "3" ]]; then
echo "--trace must be 0, 1, 2, or 3" >&2
    exit 2
fi
if [[ "$CONFIGURATION" != "Release" && "$CONFIGURATION" != "Debug" ]]; then
    echo "--configuration must be Release or Debug" >&2
    exit 2
fi
if [[ "$FLAVOR" == "tlm" && "$TRACE" -gt 2 ]]; then
    echo "--trace level 3 requires --flavor rtl" >&2
    exit 2
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
BUILD_DIR="$REPO_ROOT/build"

SYSTEMC_ROOT="$(cd "$REPO_ROOT/.." && pwd)/systemc-3.0.3"
if [[ ! -d "$SYSTEMC_ROOT" ]]; then
    echo "SystemC is missing. Download and unpack it beside riscv_example at $SYSTEMC_ROOT." >&2
    exit 1
fi
if ! find "$SYSTEMC_ROOT" -name SystemCLanguageConfig.cmake -print -quit | grep -q .; then
    echo "SystemC was found at $SYSTEMC_ROOT, but no SystemCLanguageConfig.cmake was found. Build or install SystemC first." >&2
    exit 1
fi

run_checked() {
    local name="$1"
    shift
    echo
    echo "== $name == "
    "$@"
}

run_checked "Configure" cmake -S "$REPO_ROOT" -B "$BUILD_DIR" "-DSYSTEMC_ROOT=$SYSTEMC_ROOT"
run_checked "Build" cmake --build "$BUILD_DIR" --config "$CONFIGURATION"
run_checked "CTest suite" ctest --test-dir "$BUILD_DIR" -C "$CONFIGURATION" --output-on-failure

EXECUTABLE=""
for candidate in \
    "$BUILD_DIR/$CONFIGURATION/riscv_tlm" \
    "$BUILD_DIR/$CONFIGURATION/riscv_tlm.exe" \
    "$BUILD_DIR/riscv_tlm" \
    "$BUILD_DIR/riscv_tlm.exe"; do
    if [[ -x "$candidate" ]]; then
        EXECUTABLE="$candidate"
        break
    fi
done

if [[ -z "$EXECUTABLE" ]]; then
    echo "Could not find riscv_tlm executable under $BUILD_DIR" >&2
    exit 1
fi

mkdir -p "$BUILD_DIR"

for source in sum_1_to_100.s all_opcodes.s; do
    hex="$BUILD_DIR/$source.hex"
    expected="5050"
    [[ "$source" == "all_opcodes.s" ]] && expected="1"

    run_checked "Assemble $source" \
        python3 "$REPO_ROOT/tools/assembler.py" "$REPO_ROOT/tests/$source" -o "$hex"
    run_checked "Run $source ($FLAVOR, trace=$TRACE)" \
        "$EXECUTABLE" "$hex" --flavor "$FLAVOR" --trace "$TRACE" \
        --expect-x10 "$expected" --coverage
done

if [[ -f "$REPO_ROOT/tests/fibonacci.hex" ]]; then
    run_checked "Run Fibonacci ($FLAVOR, trace=$TRACE)" \
        "$EXECUTABLE" "$REPO_ROOT/tests/fibonacci.hex" --flavor "$FLAVOR" --trace "$TRACE" \
        --expect-x10 55 --coverage
fi
