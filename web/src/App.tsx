import { useEffect, useState } from 'react';
import './event-feed.css';
import { getEventStreamUrl, getSystemStatus, isApiConfigured } from './api/client';
import type { EngineEvent, SystemStatus } from './api/types';
import {
  Activity, ArrowDownRight, ArrowUpRight, BarChart3, Bell,
  ChevronRight, CircleHelp, ClipboardList, Clock3,
  Gauge, LayoutDashboard, Menu, ReceiptText, Search,
  ShieldCheck, SlidersHorizontal, Sparkles, X,
} from 'lucide-react';

type PageId = 'overview' | 'market' | 'strategies' | 'risk' | 'orders' | 'reports';
type NavItem = { id: PageId; label: string; icon: typeof LayoutDashboard; description: string };

const navItems: NavItem[] = [
  { id: 'overview', label: '总览', icon: LayoutDashboard, description: '系统运行状态与核心指标' },
  { id: 'market', label: '行情监控', icon: BarChart3, description: '市场数据与行情源状态' },
  { id: 'strategies', label: '策略管理', icon: SlidersHorizontal, description: '策略配置、运行状态与版本' },
  { id: 'risk', label: '风险控制', icon: ShieldCheck, description: '风险参数、熔断与安全状态' },
  { id: 'orders', label: '订单与成交', icon: ReceiptText, description: '委托、成交和执行记录' },
  { id: 'reports', label: '自动复盘', icon: ClipboardList, description: '交易过程回顾与证据记录' },
];

function EmptyState({ title, detail }: { title: string; detail: string }) {
  return <div className="empty-state"><div className="empty-icon"><Activity size={19} /></div><strong>{title}</strong><span>{detail}</span></div>;
}

function MetricCard({ label, value, note, icon: Icon }: { label: string; value: string; note: string; icon: typeof Activity }) {
  return <section className="metric-card"><div className="metric-top"><span>{label}</span><span className="metric-icon"><Icon size={17} /></span></div><div className="metric-value">{value}</div><div className="metric-note">{note}</div></section>;
}

function Overview({ connectionLabel, systemStatus, recentEvents, streamState }: { connectionLabel: string; systemStatus: SystemStatus | null; recentEvents: EngineEvent[]; streamState: string }) {
  return <>
    <div className="metric-grid">
      <MetricCard label="账户权益" value="--" note="等待账户数据接入" icon={Gauge} />
      <MetricCard label="今日盈亏" value="--" note="暂无真实交易数据" icon={ArrowUpRight} />
      <MetricCard label="运行策略" value="--" note="等待引擎状态同步" icon={Sparkles} />
      <MetricCard label="当前回撤" value="--" note="暂无风险指标" icon={ArrowDownRight} />
    </div>
    <div className="content-grid">
      <section className="panel chart-panel">
        <div className="panel-heading"><div><h3>账户表现</h3><p>权益与收益变化</p></div><span className="subtle-tag">等待数据</span></div>
        <EmptyState title="尚无账户曲线" detail="连接交易引擎并接入账户数据后，这里将显示权益变化。" />
      </section>
      <section className="panel status-panel">
        <div className="panel-heading"><div><h3>系统状态</h3><p>引擎运行概况</p></div><span className={`status-pill ${connectionLabel === '运行中' || connectionLabel === '已连接' ? 'online' : connectionLabel === '连接失败' ? 'error' : 'offline'}`}><i />{connectionLabel}</span></div>
        <div className="status-list">
          <div><span>交易引擎</span><b>{connectionLabel}</b></div>
          <div><span>行情数据源</span><b>{systemStatus ? (systemStatus.marketDataConnected ? '已连接' : '未连接') : '未读取'}</b></div>
          <div><span>执行网关</span><b>{systemStatus?.executionGateway || '未读取'}</b></div>
          <div><span>风险控制</span><b>{systemStatus ? (systemStatus.riskHalted ? '已熔断' : '正常') : '未读取'}</b></div>
          <div><span>运行模式</span><b>{systemStatus?.mode || '未读取'}</b></div>
        </div>
      </section>
    </div>
    <section className="panel activity-panel"><div className="panel-heading"><div><h3>最近活动</h3><p>系统事件与交易操作</p></div><span className="subtle-tag">事件流：{streamState}</span></div>{recentEvents.length === 0 ? <EmptyState title="暂无实时事件" detail="WebSocket 连接成功并收到引擎事件后，这里会显示行情、信号、风控、订单和成交记录。" /> : <div className="event-list">{recentEvents.map(event => <div className="event-row" key={event.eventId}><span className="event-type">{event.type}</span><div className="event-main"><strong>{event.symbol || '系统事件'} · {event.action}</strong><small>{event.source || 'engine'} · {event.timestamp || '时间未知'}</small></div><div className="event-values"><b>{Number.isFinite(event.price) ? event.price : '--'}</b><small>数量 {Number.isFinite(event.qty) ? event.qty : '--'}</small></div></div>)}</div>}</section>
  </>;
}

function DataPage({ page, connectionLabel, systemStatus, recentEvents, streamState }: { page: PageId; connectionLabel: string; systemStatus: SystemStatus | null; recentEvents: EngineEvent[]; streamState: string }) {
  const config: Record<Exclude<PageId, 'overview'>, { title: string; desc: string; columns: string[]; empty: string; detail: string }> = {
    market: { title: '行情监控', desc: '查看交易品种、价格变化和行情源健康状态。', columns: ['交易品种', '最新价格', '24H 涨跌', '数据来源', '更新时间'], empty: '暂无行情数据', detail: '连接行情数据源后，市场行情将在这里展示。CSV 回放数据会明确标注为历史数据。' },
    strategies: { title: '策略管理', desc: '管理策略配置、运行状态和策略版本。', columns: ['策略名称', '交易品种', '运行模式', '策略版本', '状态'], empty: '暂无策略数据', detail: '连接引擎后读取已注册策略。参数变更应生成新的配置版本并保留审计记录。' },
    risk: { title: '风险控制', desc: '监控风险阈值、熔断状态和风险事件。', columns: ['风险项目', '当前值', '限制值', '状态', '更新时间'], empty: '风险状态尚不可用', detail: '未连接引擎前不能判断风险状态。熔断恢复必须经过授权验证，不能仅靠网页按钮解除。' },
    orders: { title: '订单与成交', desc: '追踪委托、成交和执行过程。', columns: ['订单编号', '交易品种', '方向', '委托数量', '状态'], empty: '暂无订单记录', detail: '连接执行网关后显示真实订单。每笔交易将支持从信号、风控到成交的追踪。' },
    reports: { title: '自动复盘', desc: '回顾交易过程、执行质量和证据完整度。', columns: ['复盘编号', '交易品种', '结果', '滑点估算', '生成时间'], empty: '暂无复盘报告', detail: '复盘数据将在交易事件接入后生成。当前指标不代表真实已实现盈亏或因果归因。' },
  };
  if (page === 'overview') return <Overview connectionLabel={connectionLabel} systemStatus={systemStatus} recentEvents={recentEvents} streamState={streamState} />;
  const item = config[page];
  if (page !== 'reports') {
    const eventRows = recentEvents.filter(event => {
      if (page === 'market') return event.type === 'MARKET';
      if (page === 'strategies') return event.type === 'SIGNAL';
      if (page === 'risk') return event.type === 'RISK';
      return event.type === 'ORDER' || event.type === 'TRADE';
    });
    const columns = page === 'market'
      ? ['交易品种', '最新价格', '数据来源', '更新时间']
      : page === 'strategies'
        ? ['策略名称', '交易品种', '信号', '策略版本', '时间']
        : page === 'risk'
          ? ['交易品种', '风险事件', '参考价格', '数量', '时间']
          : ['事件类型', '事件编号', '交易品种', '方向 / 动作', '数量', '价格', '时间'];
    const values = (event: EngineEvent): string[] => {
      const price = Number.isFinite(event.price) ? event.price.toLocaleString(undefined, { maximumFractionDigits: 8 }) : '--';
      const qty = Number.isFinite(event.qty) ? event.qty.toLocaleString(undefined, { maximumFractionDigits: 8 }) : '--';
      if (page === 'market') return [event.symbol || '--', price, event.source || '--', event.timestamp || '--'];
      if (page === 'strategies') return [event.strategyId || '--', event.symbol || '--', event.action || '--', event.strategyVersion || '--', event.timestamp || '--'];
      if (page === 'risk') return [event.symbol || '--', event.action || '--', price, qty, event.timestamp || '--'];
      return [event.type, event.eventId, event.symbol || '--', event.action || '--', qty, price, event.timestamp || '--'];
    };
    return <section className="panel table-panel">
      <div className="panel-heading"><div><h3>{item.title}实时事件</h3><p>{item.desc} · 数据来自只读事件流</p></div><span className="subtle-tag">{eventRows.length} 条缓存事件</span></div>
      <div className="table-scroll"><table><thead><tr>{columns.map(column => <th key={column}>{column}</th>)}</tr></thead><tbody>{eventRows.length === 0 ? <tr><td colSpan={columns.length}><EmptyState title={item.empty} detail={item.detail} /></td></tr> : eventRows.map(event => <tr key={event.eventId}>{values(event).map((value, index) => <td key={event.eventId + '-' + index}>{value}</td>)}</tr>)}</tbody></table></div>
    </section>;
  }
  return <section className="panel table-panel">
    <div className="panel-heading"><div><h3>{item.title}列表</h3><p>{item.desc}</p></div><button className="outline-button" disabled><Search size={15} />筛选</button></div>
    <div className="table-scroll"><table><thead><tr>{item.columns.map(c => <th key={c}>{c}</th>)}</tr></thead><tbody><tr><td colSpan={item.columns.length}><EmptyState title={item.empty} detail={item.detail} /></td></tr></tbody></table></div>
  </section>;
}

export default function App() {
  const [active, setActive] = useState<PageId>('overview');
  const [mobileOpen, setMobileOpen] = useState(false);
  const [connectionState, setConnectionState] = useState<'unconfigured' | 'checking' | 'connected' | 'error'>(isApiConfigured() ? 'checking' : 'unconfigured');
  const [systemStatus, setSystemStatus] = useState<SystemStatus | null>(null);
  const [recentEvents, setRecentEvents] = useState<EngineEvent[]>([]);
  const [streamState, setStreamState] = useState<'unconfigured' | 'connecting' | 'connected' | 'reconnecting'>('unconfigured');


  useEffect(() => {
    if (!isApiConfigured()) return;

    let active = true;
    let requestController: AbortController | null = null;

    const refreshStatus = async () => {
      requestController?.abort();
      const controller = new AbortController();
      requestController = controller;
      try {
        const status = await getSystemStatus(controller.signal);
        if (!active || controller.signal.aborted) return;
        setSystemStatus(status);
        setConnectionState(status.connected ? 'connected' : 'error');
      } catch {
        if (active && !controller.signal.aborted) {
          setConnectionState('error');
        }
      }
    };

    void refreshStatus();
    const timer = window.setInterval(() => void refreshStatus(), 5000);

    return () => {
      active = false;
      window.clearInterval(timer);
      requestController?.abort();
    };
  }, []);

  useEffect(() => {
    const url = getEventStreamUrl();
    if (!url) return;

    let disposed = false;
    let socket: WebSocket | null = null;
    let retryTimer: number | undefined;
    let retryDelay = 1000;

    const connect = () => {
      if (disposed) return;
      setStreamState('connecting');
      socket = new WebSocket(url);
      socket.onopen = () => {
        retryDelay = 1000;
        setStreamState('connected');
      };
      socket.onmessage = message => {
        if (typeof message.data !== 'string') return;
        try {
          const event = JSON.parse(message.data) as EngineEvent;
          if (!event.eventId || !event.type || !Number.isFinite(event.price) || !Number.isFinite(event.qty)) return;
          setRecentEvents(previous => {
            if (previous.some(item => item.eventId === event.eventId)) return previous;
            return [event, ...previous].slice(0, 30);
          });
        } catch {
          // Malformed frames are ignored; this stream is never a trading input.
        }
      };
      socket.onerror = () => socket?.close();
      socket.onclose = () => {
        if (disposed) return;
        setStreamState('reconnecting');
        retryTimer = window.setTimeout(connect, retryDelay);
        retryDelay = Math.min(retryDelay * 2, 30000);
      };
    };

    connect();
    return () => {
      disposed = true;
      if (retryTimer !== undefined) window.clearTimeout(retryTimer);
      socket?.close();
    };
  }, []);

  const connectionLabel = connectionState === 'connected'
    ? (systemStatus?.engineRunning ? '运行中' : '已连接')
    : connectionState === 'checking' ? '连接中' : connectionState === 'error' ? '连接失败' : '未配置 API';
  const current = navItems.find(item => item.id === active)!;
  const PageIcon = current.icon;

  const selectPage = (id: PageId) => { setActive(id); setMobileOpen(false); };

  return <div className="app-shell">
    {mobileOpen && <button className="mobile-scrim" aria-label="关闭菜单" onClick={() => setMobileOpen(false)} />}
    <aside className={`sidebar ${mobileOpen ? 'sidebar-open' : ''}`}>
      <div className="brand"><div className="brand-mark"><Activity size={21} /></div><div><strong>Alpha Trading</strong><span>量化交易管理平台</span></div><button className="mobile-close" onClick={() => setMobileOpen(false)} aria-label="关闭菜单"><X size={18} /></button></div>
      <div className="workspace-label">工作空间</div>
      <nav className="main-nav">{navItems.map(item => { const Icon = item.icon; return <button key={item.id} className={`nav-item ${active === item.id ? 'active' : ''}`} onClick={() => selectPage(item.id)}><Icon size={18} /><span>{item.label}</span>{active === item.id && <span className="nav-active-dot" />}</button>; })}</nav>
      <div className="sidebar-bottom"><div className="connection-card"><div className="connection-title"><span className={`connection-dot ${connectionState}`} />引擎连接</div><strong>{connectionLabel}</strong><small>{isApiConfigured() ? '只读取系统状态接口' : '配置 API 后可连接 C++ 引擎'}</small></div><div className="sidebar-footer"><span>版本 0.1.0</span><span>中文</span></div></div>
    </aside>
    <main className="main-area">
      <header className="topbar"><div className="topbar-left"><button className="mobile-menu" onClick={() => setMobileOpen(true)} aria-label="打开菜单"><Menu size={20} /></button><div className="breadcrumb">工作空间 <ChevronRight size={14} /> <strong>{current.label}</strong></div></div><div className="topbar-actions"><span className={`environment ${connectionState}`}><i />{connectionLabel}</span><button className="icon-button" aria-label="帮助"><CircleHelp size={18} /></button><button className="icon-button" aria-label="通知"><Bell size={18} /></button><div className="avatar">AT</div></div></header>
      <div className="page-content"><div className="page-heading"><div className="page-title-row"><div className="page-icon"><PageIcon size={21} /></div><div><h1>{current.label}</h1><p>{current.description}</p></div></div><div className="updated"><Clock3 size={14} />等待数据同步</div></div><DataPage page={active} connectionLabel={connectionLabel} systemStatus={systemStatus} recentEvents={recentEvents} streamState={streamState} /></div>
      <footer className="main-footer"><span>AlphaTradingEngine</span><span>仅展示已接入的数据 · 不构成投资建议</span></footer>
    </main>
  </div>;
}
