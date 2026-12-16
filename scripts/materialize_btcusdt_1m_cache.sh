#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
data_dir="${repo_root}/data/historical/binance_um/BTCUSDT"
archive_dir="${data_dir}/1m"
manifest="${archive_dir}/manifest.json"
funding_csv="${data_dir}/funding_events.csv"
output="${data_dir}/BTCUSDT_1m.csv"
temporary="${output}.tmp"
daily_raw_tmp="${data_dir}/daily_sentiment_raw.csv.tmp"
funding_daily_tmp="${data_dir}/daily_funding_raw.csv.tmp"
sentiment_output="${data_dir}/daily_sentiment_factors.csv"
sentiment_tmp="${sentiment_output}.tmp"

command -v unzip >/dev/null 2>&1 || {
  echo "[FAIL] unzip is required; no network download will be attempted." >&2
  exit 2
}
command -v sha256sum >/dev/null 2>&1 || {
  echo "[FAIL] sha256sum is required." >&2
  exit 2
}
[[ -f "${manifest}" && -f "${funding_csv}" ]] || {
  echo "[FAIL] missing 1m manifest or local funding archive." >&2
  exit 2
}

expected_rows="$(sed -n 's/^[[:space:]]*"row_count":[[:space:]]*\([0-9][0-9]*\),*/\1/p' "${manifest}" | head -n 1)"
[[ "${expected_rows}" =~ ^[0-9]+$ ]] || {
  echo "[FAIL] cannot read row_count from manifest." >&2
  exit 2
}

rm -f "${temporary}" "${daily_raw_tmp}" "${funding_daily_tmp}" "${sentiment_tmp}"
trap 'rm -f "${temporary}" "${daily_raw_tmp}" "${funding_daily_tmp}" "${sentiment_tmp}"' EXIT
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

# Aggregate daily OHLCV and taker-buy base volume from the same committed
# Binance ZIPs. Column 10 is taker-buy base asset volume in UM kline archives.
while IFS= read -r archive_name; do
  [[ -n "${archive_name}" ]] || continue
  unzip -p "${archive_dir}/${archive_name}" | awk -F, '
    $1 ~ /^[0-9]+$/ && NF >= 10 {
      day = int($1 / 86400000)
      if (!(day in seen)) {
        seen[day] = 1
        dailyHigh[day] = $3
      } else if ($3 > dailyHigh[day]) {
        dailyHigh[day] = $3
      }
      dailyClose[day] = $5
      dailyVolume[day] += $6
      dailyBuy[day] += $10
    }
    END {
      for (day in seen)
        printf "%.0f,%.12g,%.12g,%.12g,%.12g\n", day, dailyClose[day], dailyHigh[day], dailyVolume[day], dailyBuy[day]
    }
  ' >> "${daily_raw_tmp}"
done < <(grep -o '"BTCUSDT-1m-[^"]*\.zip"' "${manifest}" | tr -d '"' )

sort -t, -k1,1n -o "${daily_raw_tmp}" "${daily_raw_tmp}"
awk -F, 'NR == 1 { next } $1 ~ /^[0-9]+$/ { day=int($1/86400000); sum[day]+=$4; count[day]++ } END { for (day in count) printf "%.0f,%.12g,%d\n", day, sum[day], count[day] }' "${funding_csv}" |
  sort -t, -k1,1n > "${funding_daily_tmp}"

awk -F, '
  FNR == NR {
    fundingSum[$1] = $2
    fundingCount[$1] = $3
    next
  }
  {
    n++
    day[n] = $1
    closePrice[n] = $2
    highPrice[n] = $3
    volume[n] = $4
    buyVolume[n] = $5
  }
  END {
    print "observed_at_ms,momentum_30d,momentum_90d,drawdown_30d,downside_vol_30d,taker_buy_ratio,funding_rate_mean,funding_events"
    for (i = 1; i <= n; ++i) {
      if (i <= 90) continue
      d = day[i]
      if (fundingCount[d] <= 0 || volume[i] <= 0) continue
      momentum30 = i > 30 ? closePrice[i] / closePrice[i-30] - 1.0 : 0.0
      momentum90 = i > 90 ? closePrice[i] / closePrice[i-90] - 1.0 : 0.0
      high30 = highPrice[i]
      downsideSum = 0.0
      downsideSq = 0.0
      downsideN = 0
      {
        for (j = i-29; j <= i; ++j) {
          if (highPrice[j] > high30) high30 = highPrice[j]
          dailyReturn = closePrice[j] / closePrice[j-1] - 1.0
          if (dailyReturn < 0.0) {
            downsideSum += dailyReturn
            downsideSq += dailyReturn * dailyReturn
            downsideN++
          }
        }
      }
      drawdown30 = i >= 30 ? (high30 - closePrice[i]) / high30 : 0.0
      downsideVol = 0.0
      if (downsideN > 1) {
        variance = (downsideSq - downsideSum * downsideSum / downsideN) / (downsideN - 1)
        if (variance > 0.0) downsideVol = sqrt(variance)
      }
      buyRatio = buyVolume[i] / volume[i]
      if (buyRatio < 0.0) buyRatio = 0.0
      if (buyRatio > 1.0) buyRatio = 1.0
      fundingMean = fundingSum[d] / fundingCount[d]
      observedAt = (d + 1) * 86400000 - 1
      printf "%.0f,%.12g,%.12g,%.12g,%.12g,%.12g,%.12g,%d\n", observedAt, momentum30, momentum90, drawdown30, downsideVol, buyRatio, fundingMean, fundingCount[d]
    }
  }
' "${funding_daily_tmp}" "${daily_raw_tmp}" > "${sentiment_tmp}"

factor_rows="$(awk 'END { if (NR > 0) print NR - 1; else print 0 }' "${sentiment_tmp}")"
[[ "${factor_rows}" -gt 90 ]] || {
  echo "[FAIL] insufficient daily sentiment factor rows: ${factor_rows}" >&2
  exit 5
}

mv "${temporary}" "${output}"
mv "${sentiment_tmp}" "${sentiment_output}"
rm -f "${daily_raw_tmp}" "${funding_daily_tmp}"
trap - EXIT
echo "[PASS] created ${output} from ${archive_count} checksummed local archives."
echo "[PASS] created ${sentiment_output} from OHLCV, taker-buy volume and local funding history."
echo "[INFO] this step uses committed ZIP files only; it performs no network download."
