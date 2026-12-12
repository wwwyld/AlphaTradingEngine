# C++ Control Plane

## Purpose

The control plane is a read-only adapter around one engine instance. It must not
construct a second Engine, call mutable strategy/risk/account methods from a
request thread, or provide order/strategy/circuit-breaker mutation routes.

## Runtime ownership

```mermaid
flowchart LR
 CLI[CLI / Process] --> HOST[EngineHost]
 HOST --> ENGINE[Single Engine]
 ENGINE --> SNAP[Immutable EngineStatusSnapshot]
 SNAP --> HTTP[ControlHttpServer]
 HTTP --> WEB[Dashboard]
```

- `EngineHost` owns one `Engine` and runs it on one worker thread.
- Engine publishes immutable snapshots using C++17 atomic shared-pointer operations.
- HTTP handlers copy a snapshot and serialize it; they do not access mutable business objects.
- The CLI and control plane share the same EngineHost. They must never create separate engines.

## Current endpoint

`GET http://127.0.0.1:8080/api/v1/system/status`

The server is loopback-only. The first implementation supports only:
- `GET /api/v1/system/status`
- `OPTIONS /api/v1/system/status` for CORS preflight

Other methods and routes are rejected. Request headers are bounded and read timeouts
are applied. Responses use `Cache-Control: no-store`.

The process currently starts the control API on port 8080. The server class also
supports port 0 for tests, which asks the operating system to allocate an available
port.

## CORS and network security

The default allow-list is the repository's GitHub Pages origin and local Vite
development origin. CORS is not authentication: it only controls browser access.
Any local process able to connect to loopback can query this read-only endpoint.

The listener rejects non-loopback bind addresses. It does not provide TLS or
authentication and must not be exposed directly to the public internet. A future
remote deployment requires a reviewed TLS termination, authentication, rate
limiting, origin allow-list, and firewall configuration.

## Status semantics

- `connected` means the HTTP status provider returned a snapshot; it does not mean
  the exchange or market-data provider is connected.
- `engineRunning` is true only while Engine reports its RUNNING lifecycle.
- `marketDataConnected` currently means the configured source successfully started.
  A CSV replay source is labelled `CSV_REPLAY`; it is not a live exchange feed.
- `executionGateway` identifies the configured gateway. The current default is
  `PaperExecutionGateway`.
- `riskHalted` reflects the persistent circuit breaker or risk manager halt state.
- Internal error strings and filesystem paths are deliberately not included in the
  public JSON response.

## Deliberate omissions

There is no WebSocket endpoint yet. There are no order placement, cancel, strategy
mutation, account-data, or circuit-breaker recovery endpoints. WebSocket event
streaming is a separate next milestone and will remain read-only.
