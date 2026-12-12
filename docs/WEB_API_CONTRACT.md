# Web API Contract (v1)

This document defines the first read-only contract between the GitHub Pages frontend and the C++ engine. It is a contract only: the current C++ executable does not yet expose this HTTP endpoint.

## Scope

- The first integration endpoint is read-only: `GET /api/v1/system/status`.
- The web UI must never infer a live trading state from missing fields.
- This API does not expose order placement, strategy mutation, API credentials, private keys, or circuit-breaker recovery.
- The endpoint reports the process's actual runtime state. It must not report demo values as live exchange data.

## Request

```http
GET /api/v1/system/status HTTP/1.1
Accept: application/json
Cache-Control: no-cache
```

The frontend obtains the API origin from the build-time `VITE_API_BASE_URL` setting and polls this endpoint every five seconds.

## Success response

HTTP `200 OK`, `Content-Type: application/json`:

```json
{
  "connected": true,
  "engineRunning": true,
  "mode": "PAPER",
  "engineVersion": "0.1.0",
  "marketDataConnected": false,
  "executionGateway": "PaperExecutionGateway",
  "riskHalted": false,
  "observedAt": "2026-12-12T12:00:00Z"
}
```

Field meanings:

| Field | Type | Meaning |
|---|---|---|
| `connected` | boolean | API process can provide a valid engine snapshot |
| `engineRunning` | boolean | Engine is currently running, not merely that HTTP is reachable |
| `mode` | string | `PAPER`, `SHADOW`, `LIVE_READONLY`, `LIVE_TRADE`, or `UNKNOWN` |
| `engineVersion` | string | Build or release version |
| `marketDataConnected` | boolean | Configured market data source is currently healthy |
| `executionGateway` | string | Actual configured gateway name, or `UNKNOWN` |
| `riskHalted` | boolean | Persisted/current risk circuit-breaker state |
| `observedAt` | string | UTC timestamp in ISO-8601 format when the snapshot was produced |

If a value cannot be established, the backend must return a documented unknown state rather than fabricate a healthy value. The initial TypeScript contract currently uses booleans for connectivity; before production, unavailable/unknown states should be represented explicitly (for example, `null` or a status enum) and the frontend type updated accordingly.

## Error response

Use a non-2xx HTTP status and a stable JSON shape:

```json
{
  "code": "ENGINE_UNAVAILABLE",
  "message": "Engine status is currently unavailable",
  "requestId": "request-correlation-id"
}
```

Do not include stack traces, filesystem paths, exchange credentials, environment variable values, or private data.

## Security and deployment requirements

1. Serve remote API access over HTTPS. Do not embed API keys, exchange secrets, wallet keys, or long-lived bearer tokens in the static bundle.
2. Require authentication before exposing operational status outside a trusted local environment. A public GitHub Pages site is not an authentication boundary.
3. Restrict CORS to the exact frontend origin (for this repository's Pages site: `https://yuanlongdong.github.io`); do not use wildcard origins with credentials.
4. Do not enable credentialed cross-origin requests unless a reviewed authentication design explicitly requires them. The current browser client sends `credentials: 'omit'`.
5. The API must bind to loopback by default for local-only use. Remote exposure requires explicit configuration, TLS termination, authentication, and firewall controls.
6. Return a thread-safe snapshot. HTTP handlers must not call mutable Engine internals directly or block the engine thread.
7. Do not return account balances, positions, orders, or fills from this status endpoint. Those require separately scoped contracts and authorization.

## C++ implementation boundary

The API server should live in an adapter/control-plane layer around the engine, not inside strategy or risk business logic. It should read an immutable status snapshot published by the engine host. HTTP request threads must not directly mutate the Engine.

Before implementing this endpoint, reconcile the implementation against the current engine host and run-mode abstractions on the engine-hardening branch. Do not add a second Engine instance just to serve the web UI.

## Frontend configuration

Copy `web/.env.example` to a local environment file and set `VITE_API_BASE_URL` to the API origin. Vite embeds this value into the static build, so it must never contain a secret.

GitHub Pages builds are static. A production API URL must be configured through the repository's deployment environment only after the API has a real HTTPS endpoint and an approved authentication/CORS design. Until then the published UI should remain in the explicit not-connected state.
