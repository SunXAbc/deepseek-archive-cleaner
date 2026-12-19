# DeepSeek 归档对话管理器

C++ / Qt 6 桌面程序：枚举 DeepSeek Harness 的**已归档对话**，列表勾选批量删除，并清理对应的归档登记、工作区归属、投影缓存、会话日志，以及仅被归档对话引用的附件对象和图片缓存。

界面采用 Apple HIG 风格：浅灰底、圆角卡片、SF Symbols 风格矢量图标、圆形勾选控件与 iOS 开关。

**本项目与 DeepSeek 官方无关**，只读取本机 `DSH_HOME`（默认 `%USERPROFILE%\.dsh`）下的数据。

![主界面](docs/screenshot.png)

## 下载

**[Windows x64 便携版 ZIP](https://github.com/SunXAbc/deepseek-archive-cleaner/releases/latest/download/DSHArchiveManager-Windows-x64-portable.zip)**

解压后双击 `DSHArchiveManager.exe` 即可运行（已内置 Qt 运行时与 Node.js，无需安装开发环境）。

校验值与版本说明见 [Releases](https://github.com/SunXAbc/deepseek-archive-cleaner/releases/latest)。

## 功能

- **枚举归档对话**：读取 `storages/workspace.json` 的 `global.archivedSessionIds`，用 Node.js 解码 `sessions/` 下的 zstd 会话日志，列出标题、会话 ID、附件数、轮数、最近活动时间和体积。
- **勾选删除**：每行圆形复选框，支持全选、取消全选、按标题/ID/工作目录搜索过滤；点击行在右侧查看详情。
- **深度清理**（默认开启，可关闭）：
  - 删除会话目录 `sessions/<project>/<session-id>/`
  - 删除投影缓存 `storages/session_projcache/sessions/<session-id>.json`
  - 从 `workspace.json` 的 `archivedSessionIds`、`pinnedSessionIds` 和工作区 `sessionIds` 中移除登记
  - 删除不再被任何保留对话引用的附件对象 `attachments/v1/objects/xx/<sha256>`（以及 `file-objects` / `files` 别名）和 `cache/attachments/request-images` 中对应的图片变体
  - 同步更新 `llm-deepseek/files-v3.json` 索引
- **级联子会话**：由所选对话派生的子会话（`parentSession` 指向被选会话）会列出并一并删除。
- **运行检测**：删除前检测 DeepSeek Harness 是否在运行，若在运行会提示强制退出；取消则不做任何修改。
- **备份与回滚**：删除前把 `workspace.json`、`files-v3.json` 和 `delete.log` 备份到应用数据目录的 `backups/<时间戳>/`；`workspace.json` 写入失败时自动还原。

## 本机数据布局（已按当前版本核对）

| 数据 | 位置 |
| --- | --- |
| 归档索引 | `storages/workspace.json` → `global.archivedSessionIds` |
| 会话日志 | `sessions/<项目目录>/<session-id>/session.v4.jsonl.zstd`（zstd 帧拼接） |
| 投影缓存 | `storages/session_projcache/sessions/<session-id>.json` |
| 附件对象 | `attachments/v1/objects/<前2位>/<sha256>`（Windows 下为只读文件） |
| 图片请求缓存 | `cache/attachments/request-images/<前2位>/<variantId>` |
| Files API 索引 | `llm-deepseek/files-v3.json` |

标题与附件引用来自压缩会话日志（用 Node.js 的 `zlib.zstdDecompressSync` 解码）。找不到 Node.js 时仍可枚举会话并删除日志与索引，但标题、附件数和独占附件清理不可用。

## 运行

双击 `DSHArchiveManager.exe`。

- 默认数据目录为 `%USERPROFILE%\.dsh`（或环境变量 `DSH_HOME`），可在右上角「更改数据目录」切换。
- 勾选左侧圆形复选框或使用「全选 / 取消全选」，点击「删除所选…」后在确认框中核对数量与可释放空间，再点「删除」。
- 「深度清理」开关决定是否同时清理独占附件与图片缓存。程序只删除**删除后不再被任何保留对话引用**的附件。
- 存在未完整解码的会话日志或会话目录删除失败时，程序会跳过附件与图片缓存清理，避免误删。

## 发布包

- `DSHArchiveManager.exe` — 主程序
- `Qt6*.dll`、`platforms/`、`styles/` 等 — Qt 运行时（`windeployqt` 部署）
- `node/node.exe` — 内置 Node.js 运行时（日志解码）
- `helper/dsh_inspect.js` — 会话日志扫描脚本
- `app.ico` — 应用图标

## 从源码构建

环境：Qt 6.8.3（msvc2022_64）、MSVC v143、Windows SDK 10.0.28000.0（Windows 10/11 SDK 即可）。

```powershell
.\build.ps1
```

脚本会自动探测 Qt（`QTDIR` 或常见安装目录）、MSVC（`vswhere` 或 `MSVC_TOOLS`）与 Node.js，完成 `cliaudit` 自检工具（可选）、主程序编译、`windeployqt` 部署、图标/扫描脚本复制和 Node.js 运行时打包。

仅重建主程序：

```powershell
.\build.ps1 -SkipDeploy -SkipCli
```

可选环境变量：`QTDIR`、`MSVC_TOOLS`、`DSH_NODE`。

## 源码结构

```text
DSHArchiveManager.pro       qmake 工程
app.rc / app.ico            程序图标资源
build.ps1                   构建与部署脚本
src/
  dshstore.h/.cpp           扫描、删除计划、执行与回滚（DshStore）
  mainwindow.h/.cpp         Qt 界面（MainWindow、SwitchButton、CheckCircle 等）
  main.cpp                  入口
  cliaudit.cpp              无界面自检工具：cliaudit --data <home> --scan|--clean
  helper/dsh_inspect.js     扫描 sessions/ 下 zstd 帧，提取标题/时间/附件引用
cli/cliaudit.pro            cliaudit 工程
docs/screenshot.png         界面截图
```

## 使用须知

- 深度清理**不可撤销**。确认框会列出将被删除的日志、独占附件、图片缓存的数量与体积。
- 只删除对话数据，不会触碰工作区里的源代码或其他文件。
- 存在未完整解码的日志时，跳过附件清理；要彻底清理请先修复或单独处理异常日志。
- 程序不含自动更新、遥测或网络上传。

## 许可证

[MIT](LICENSE)
