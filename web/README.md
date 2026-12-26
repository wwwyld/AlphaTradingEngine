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

## 当前边界

- 当前版本是静态前端骨架，所有交易指标均显示占位状态，不会伪造账户或行情数据。
- GitHub Pages 不运行 C++ 服务。后续由 C++ 引擎提供 REST / WebSocket API，网页再接入数据。
- 不要把交易所 API Secret、私钥或其他凭据写入前端代码、构建变量或浏览器存储。
- 当前未开放实盘交易操作。

## API integration contract

See [docs/WEB_API_CONTRACT.md](../docs/WEB_API_CONTRACT.md) for the read-only system-status endpoint, response fields, security requirements, and C++ adapter boundary. The endpoint is not implemented by the current engine yet.
