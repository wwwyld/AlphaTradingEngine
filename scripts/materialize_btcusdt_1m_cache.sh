#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
data_dir="${repo_root}/data/historical/binance_um/BTCUSDT"
archive_dir="${data_dir}/1m"
manifest="${archive_dir}/manifest.json"
output="${data_dir}/BTCUSDT_1m.csv"
temporary="${output}.tmp"

command -v unzip >/dev/null 2>&1 || {
  echo "[FAIL] unzip is required; no network download will be attempted." >&2
  exit 2
}
command -v sha256sum >/dev/null 2>&1 || {
  echo "[FAIL] sha256sum is required." >&2
  exit 2
}
[[ -f "${manifest}" ]] || {
  echo "[FAIL] missing archive manifest: ${manifest}" >&2
  exit 2
}

expected_rows="$(sed -n 's/^[[:space:]]*"row_count":[[:space:]]*\([0-9][0-9]*\),*/\1/p' "${manifest}" | head -n 1)"
[[ "${expected_rows}" =~ ^[0-9]+$ ]] || {
  echo "[FAIL] cannot read row_count from manifest." >&2
  exit 2
}

rm -f "${temporary}"
trap 'rm -f "${temporary}"' EXIT
printf 'ALPHA_KLINES_V1\nBTCUSDT,1m\n' > "${temporary}"

archive_count=0
while IFS= read -r archive_name; do
  [[ -n "${archive_name}" ]] || continue
  archive="${archive_dir}/${archive_name}"
  checksum="${archive}.CHECKSUM"
  [[ -f "${archive}" && -f "${checksum}" ]] || {
    echo "[FAIL] archive or checksum missing: ${archive_name}" >&2
    exit 3
  }
  (
    cd "${archive_dir}"
    sha256sum -c "$(basename "${checksum}")"
  )
  unzip -p "${archive}" | awk -F, '
    $1 ~ /^[0-9]+$/ && NF >= 7 {
      print $1 "," $7 "," $2 "," $3 "," $4 "," $5 "," $6
    }
  ' >> "${temporary}"
  archive_count=$((archive_count + 1))
done < <(grep -o '"BTCUSDT-1m-[^"]*\.zip"' "${manifest}" | tr -d '"')

[[ "${archive_count}" -gt 0 ]] || {
  echo "[FAIL] manifest contains no 1m archives." >&2
  exit 3
}

awk -F, -v expected="${expected_rows}" '
  NR <= 2 { next }
  {
    if (NF != 7 || $1 !~ /^[0-9]+$/ || $2 !~ /^[0-9]+$/) exit 10
    if (count > 0 && $1 - previous != 60000) exit 11
    if (count == 0) first = $1
    previous = $1
    count++
  }
  END {
    if (count != expected) exit 12
    printf "rows=%d first_open_ms=%s last_open_ms=%s\n", count, first, previous
  }
' "${temporary}" || {
  echo "[FAIL] extracted 1m data failed row-count or continuity validation." >&2
  exit 4
}

mv "${temporary}" "${output}"
trap - EXIT
echo "[PASS] created ${output} from ${archive_count} checksummed local archives."
echo "[INFO] this step uses committed ZIP files only; it performs no network download."
