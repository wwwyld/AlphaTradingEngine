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


export type EngineEventType =
  | 'MARKET' | 'SIGNAL' | 'ORDER' | 'TRADE'
  | 'RISK' | 'RESEARCH' | 'DECISION';

export interface EngineEvent {
  type: EngineEventType;
  eventId: string;
  correlationId: string;
  schemaVersion: number;
  source: string;
  strategyId: string;
  strategyVersion: string;
  symbol: string;
  action: string;
  timestamp: string;
  price: number;
  qty: number;
}
