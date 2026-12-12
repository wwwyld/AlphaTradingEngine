import type { ApiError, SystemStatus } from './types';

const configuredBaseUrl = import.meta.env.VITE_API_BASE_URL?.trim();

export const apiBaseUrl = configuredBaseUrl
  ? configuredBaseUrl.replace(/\/+$/, '')
  : '';

export function isApiConfigured(): boolean {
  return apiBaseUrl.length > 0;
}

async function getJson<T>(path: string, signal?: AbortSignal): Promise<T> {
  if (!apiBaseUrl) {
    throw new Error('尚未配置交易引擎 API 地址');
  }

  const response = await fetch(`${apiBaseUrl}${path}`, {
    method: 'GET',
    headers: { Accept: 'application/json' },
    credentials: 'omit',
    cache: 'no-store',
    signal,
  });

  if (!response.ok) {
    let detail: Partial<ApiError> = {};
    try {
      detail = await response.json() as Partial<ApiError>;
    } catch {
      // Keep the HTTP status as the fallback diagnostic.
    }
    throw new Error(detail.message || `API 请求失败（HTTP ${response.status}）`);
  }

  return response.json() as Promise<T>;
}

/** Read-only endpoint; no order or account mutation is exposed by this client. */
export function getSystemStatus(signal?: AbortSignal): Promise<SystemStatus> {
  return getJson<SystemStatus>('/api/v1/system/status', signal);
}


/** Read-only event stream. Derives ws/wss from the configured REST origin. */
export function getEventStreamUrl(): string | null {
  if (!apiBaseUrl) return null;
  try {
    const endpoint = new URL('/api/v1/events', apiBaseUrl);
    endpoint.protocol = endpoint.protocol === 'https:' ? 'wss:' : 'ws:';
    return endpoint.toString();
  } catch {
    return null;
  }
}
