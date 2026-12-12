export type EngineMode = 'PAPER' | 'SHADOW' | 'LIVE_READONLY' | 'LIVE_TRADE' | 'UNKNOWN';

export interface SystemStatus {
  connected: boolean;
  engineRunning: boolean;
  mode: EngineMode;
  engineVersion: string;
  marketDataConnected: boolean;
  executionGateway: string;
  riskHalted: boolean;
  observedAt: string;
}

export interface ApiError {
  code: string;
  message: string;
  requestId?: string;
}
