# AlphaTradingEngine Web

中文量化交易管理界面，使用 React、TypeScript 和 Vite 构建，部署目标为 GitHub Pages。

## 本地开发

```bash
cd web
npm install
npm run dev
```

## 构建检查

```bash
npm ci
npm run build
npm run preview
```

## GitHub Pages

项目使用 GitHub Actions 构建 `web/dist` 并发布到 GitHub Pages。Vite base path 当前配置为 `/AlphaTradingEngine/`。

在仓库 Settings → Pages 中，将 Build and deployment 的 Source 设置为 **GitHub Actions**。首次发布需要仓库管理员启用 Pages，并允许 Actions 写入 Pages 部署。

## 本地连接 C++ 引擎

启动 C++ CLI 后，本机提供两个只读接口：

- REST：\`http://127.0.0.1:8080/api/v1/system/status\`
- WebSocket：\`ws://127.0.0.1:8081/api/v1/events\`

本地开发时，在 \`web/.env.local\` 设置：

\`\`\`dotenv
VITE_API_BASE_URL=http://127.0.0.1:8080
\`\`\`

然后运行 \`npm run dev\`。Dashboard 会轮询状态接口，并自动将本地 REST 端口 8080 映射到 WebSocket 端口 8081，展示最近 30 条引擎事件。若远程网关使用不同的 WS 地址，可额外设置 `VITE_WS_URL=wss://your-host/api/v1/events`。

## 当前边界

- 账户权益、PnL、策略配置、订单历史和复盘报告仍未接入真实 API；没有数据时继续显示占位状态。
- GitHub Pages 只托管静态网页，不能访问用户电脑的 \`127.0.0.1\`。远程使用必须部署独立 HTTPS/WSS 网关并实现认证、授权和速率限制。
- 当前 C++ REST/WS 服务仅绑定 loopback，没有 TLS/认证，不得公网暴露。
- 不要把交易所 API Secret、私钥或其他凭据写入前端代码、构建变量或浏览器存储。
- 当前未开放实盘交易操作。

## API integration contract

See [docs/WEB_API_CONTRACT.md](../docs/WEB_API_CONTRACT.md) for the read-only system-status endpoint, response fields, security requirements, and C++ adapter boundary. The C++ implementation is proposed in the stacked control-plane PR #12; the local endpoint is loopback-only and must not be exposed to the public internet.
