# Web API Contract (v1)

## System status

`GET /api/v1/system/status` is read-only. The current C++ implementation is
available on loopback at `http://127.0.0.1:8080/api/v1/system/status` while
the CLI process is running.

Example response:

```json
{
  "connected": true,
  "engineRunning": true,
  "lifecycle": "RUNNING",
  "mode": "PAPER",
  "engineVersion": "0.1.0",
  "marketDataConnected": true,
  "marketDataSource": "CSV_REPLAY",
  "executionGateway": "PaperExecutionGateway",
  "riskHalted": false,
  "observedAt": "2026-12-12T12:00:00Z",
  "ordersSubmitted": 0,
  "ordersDenied": 0,
  "riskRejections": 0,
  "averageSubmitLatencyMs": 0
}
```

The fields used by the current dashboard are `connected`, `engineRunning`,
`mode`, `engineVersion`, `marketDataConnected`, `executionGateway`,
`riskHalted`, and `observedAt`. Additional lifecycle and aggregate metrics
are informational. Internal error messages and filesystem paths are excluded.

Semantics:
- `connected` means the HTTP handler returned a snapshot; it does not mean the exchange is connected.
- `engineRunning` is true only while the Engine lifecycle is RUNNING.
- `marketDataConnected` means the configured source successfully started. CSV replay is not live market data.
- `executionGateway` reports the configured gateway. The default is paper-only.
- `riskHalted` reflects the risk manager or persistent circuit breaker halt.

## Local transport

The current listener binds only to `127.0.0.1`, port 8080. It supports
`GET` and CORS `OPTIONS` for the status route only. Request headers are
bounded; receive timeouts are applied; responses disable caching.

The default CORS allow-list contains:
- `https://yuanlongdong.github.io`
- `http://localhost:5173`

CORS is not authentication. Any local process can access a loopback listener.
This local server has no TLS or authentication and must not be exposed to the
public internet. A remote deployment needs a separately reviewed HTTPS,
authentication, authorization, rate-limit, CORS, and firewall design.

## Explicitly unsupported

No order placement, cancellation, strategy mutation, account/position disclosure,
or circuit-breaker recovery route exists. WebSocket event streaming is not yet
implemented. These capabilities require separate contracts and security reviews.


## WebSocket event stream

\`ws://127.0.0.1:8081/api/v1/events\` is a read-only RFC 6455 endpoint.
The server accepts only the configured exact browser Origin allow-list and
sends JSON text frames. Event payloads contain event identity, correlation,
schema version, source, strategy provenance, symbol, action, timestamp, price,
and quantity.

The engine EventBus observer only serializes and enqueues. The global pending
queue and each client queue are bounded. Slow clients are disconnected when
their individual queue fills; global queue overflow drops the newest event and
increments a diagnostic counter. There is no replay/resume guarantee: use the
append-only event journal for historical reconstruction.

Client application data frames are rejected. Close, ping, and pong control
frames are handled. The service binds to loopback only and has no TLS or
authentication; never expose it directly to the public internet.
