# Security Policy

## Project status

AlphaTradingEngine is an under-development research project and is not approved for production trading. Do not connect an account with withdrawal permissions. Do not use real funds based solely on a passing build or CI run.

## Reporting a vulnerability

Do not publish credentials, API keys, private account data, or an exploitable vulnerability in a public issue. Contact the repository owner privately through GitHub's repository security advisory mechanism, if enabled. Include affected commit, impact, reproduction steps, and a suggested mitigation where possible.

## Credential handling

- Keep real credentials outside the repository and source tree.
- Never commit `.env`, private keys, API secrets, signed requests, account exports, or logs containing sensitive values.
- Use API keys with the minimum required permissions. Disable withdrawals.
- Prefer IP restrictions and separate testnet credentials.
- Rotate credentials immediately if exposure is suspected.
- Do not paste secrets into issues, pull requests, chat, CI logs, or screenshots.

## Security checks

Pull requests run automated build/test checks, CodeQL C++ static analysis, and Gitleaks secret scanning. Dependency Review is not currently enabled for this private repository because GitHub reports that the required Dependency Graph / GitHub Advanced Security capability is unavailable. Enable the repository's dependency graph/security feature if the account plan supports it; until then, review system dependencies (libcurl/OpenSSL) and update them through the host package manager. Automated scanners are not a substitute for code review, dependency patching, threat modeling, or operational controls.

## Safe operation

The current engine contains demonstration market data in its run loop. `live_trade` must not be used with real funds. Production use requires a separately reviewed live market-data path, order gateway, risk controls, reconciliation, recovery, monitoring, and operational runbook.
