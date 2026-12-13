#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PAPER_BINARY="${PAPER_BINARY:-${ROOT_DIR}/build/binance_trader}"
DURATION_SECONDS="${DURATION_SECONDS:-86400}"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
STATE_DIR="${STATE_DIR:-${ROOT_DIR}/runtime/paper-soak}"
LOG_DIR="${LOG_DIR:-${ROOT_DIR}/logs/paper-soak}"
LOG_FILE="${LOG_DIR}/paper-${STAMP}.log"

if [[ ! "${DURATION_SECONDS}" =~ ^[0-9]+$ ]] || (( DURATION_SECONDS < 60 )); then
    echo "DURATION_SECONDS must be an integer >= 60" >&2
    exit 2
fi
if [[ ! -x "${PAPER_BINARY}" ]]; then
    echo "Paper binary not found or not executable: ${PAPER_BINARY}" >&2
    echo "Build with: cmake -S . -B build -DBUILD_TESTING=ON && cmake --build build --parallel" >&2
    exit 2
fi
command -v timeout >/dev/null 2>&1 || {
    echo "GNU timeout is required (coreutils)" >&2
    exit 2
}

mkdir -p "${STATE_DIR}" "${LOG_DIR}"
export ALPHA_EXECUTION_STATE_FILE="${STATE_DIR}/execution_state.csv"
export ALPHA_EVENT_STORE_FILE="${STATE_DIR}/events.journal"
export ALPHA_RISK_STATE_FILE="${STATE_DIR}/risk_state.dat"
export ALPHA_CIRCUIT_BREAKER_STATE_FILE="${STATE_DIR}/circuit_breaker.log"
export ALPHA_POST_MORTEM_REPORT_FILE="${STATE_DIR}/post_mortem.txt"

echo "Starting live-market PAPER soak for ${DURATION_SECONDS}s"
echo "Market data: Binance USD-M BTCUSDT 15m/1h/4h public endpoints"
echo "Execution: local simulated fills only; no exchange order endpoints"
echo "Paper baseline: 100 USDT; existing state in this directory will be resumed"
echo "Log: ${LOG_FILE}"
echo "State: ${STATE_DIR}"

set +e
timeout --signal=INT --kill-after=30s "${DURATION_SECONDS}s" \
    "${PAPER_BINARY}" --market-source=binance-mtf --run-mode=paper 2>&1 | tee "${LOG_FILE}"
STATUS=${PIPESTATUS[0]}
set -e

if [[ "${STATUS}" -eq 124 ]]; then
    echo "Soak duration completed. Inspect the log and post-mortem report before accepting the run."
elif [[ "${STATUS}" -eq 0 ]]; then
    echo "Engine exited before the requested soak duration. Treat this run as incomplete." >&2
    exit 1
else
    echo "Engine/timeout exited with status ${STATUS}. Treat this run as failed." >&2
    exit "${STATUS}"
fi

if [[ ! -s "${ALPHA_POST_MORTEM_REPORT_FILE}" ]]; then
    echo "Post-mortem report missing; treat this run as failed." >&2
    exit 1
fi

echo "Post-mortem: ${ALPHA_POST_MORTEM_REPORT_FILE}"
