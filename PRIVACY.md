# 隐私与安全边界

本工具在本地运行，不包含任何网络请求、遥测、自动更新或上传逻辑。

## 读取的数据

程序只读取 `DSH_HOME`（默认 `%USERPROFILE%\.dsh`，或环境变量 `DSH_HOME` / 界面中选择的数据目录）下的以下内容：

- `storages/workspace.json`：`global.archivedSessionIds`、`global.pinnedSessionIds`、`tables.workspaces.*.sessionIds`
- `sessions/<项目>/<session-id>/session*.jsonl.zstd`：会话头（id、cwd、parentSession、createdAt、delegationDepth）、`session/title` 标题事件、首条用户消息（用于无标题会话的显示名）、时间戳，以及附件引用 `attachmentId`
- `storages/session_projcache/sessions/<session-id>.json`：标题与本轮对话轮数
- `attachments/v1/objects/xx/<sha256>`、`file-objects`、`files`：只读取大小与存在性
- `cache/attachments/request-images/xx/<variantId>`：只读取大小与存在性
- `llm-deepseek/files-v3.json`：`attachmentId` / `variantId` 映射

## 不读取的数据

- 不读取 `%USERPROFILE%\.dsh\.credentials.yaml`、`.anonymous-user-id` 或任何凭据、Cookie、API Key。
- 不读取工作区中的文件内容，只统计会话目录自身的大小。
- 不读取其他用户目录或系统设置。

## 写入与删除

- 仅在用户确认后，删除所选归档会话的会话目录、投影缓存、归档/工作区登记，以及在开启深度清理时删除不再被任何保留对话引用的附件对象和图片缓存。
- 写入前把 `workspace.json`、`files-v3.json` 与 `delete.log` 备份到应用数据目录 `%LOCALAPPDATA%\DSHArchiveManager\backups\<时间戳>\`（若设置了 `DSH_ARCHIVE_APP_DATA` 则使用该目录）。
- 若 `workspace.json` 写入失败，会从备份恢复。
- 不修改工作区中的源代码或其他文件。

## 界面与外部进程

- 界面只显示标题、会话 ID、工作目录与统计信息。
- 日志解码由随程序打包的 Node.js 脚本 `helper/dsh_inspect.js` 完成；脚本只读本地会话日志并向标准输出打印 JSON。
- 删除前若检测到 `DeepSeek Harness.exe` 正在运行，会询问是否强制退出；用户取消时不做任何修改。

## 发布包

- 发布包不包含构建产物（`.obj`、`.pdb`）、测试数据、真实会话存档、日志、截图外的个人数据或本机路径信息。
- `docs/screenshot.png` 仅包含会话标题、ID 与目录统计，不含对话正文。

如有隐私问题请在仓库 Issues 中提出。
