# DeepSeek Archive Conversation Manager

A C++ / Qt 6 desktop tool that lists the **archived conversations** of DeepSeek Harness, lets you select them with checkboxes, and deletes their data: session logs, projection cache, archive/workspace registrations, and attachments / image caches that are referenced only by the archived conversations being removed.

UI follows an Apple HIG-inspired style: light gray canvas, rounded cards, SF Symbols-style vector icons, circular check controls and an iOS switch.

**Not affiliated with DeepSeek.** The tool only reads the local `DSH_HOME` directory (default `%USERPROFILE%\.dsh`).

![Main window](docs/screenshot.png)

## Features

- **Enumerate archived sessions** from `storages/workspace.json` (`global.archivedSessionIds`). Titles, timestamps and attachment references are decoded from the zstd session logs under `sessions/` with a bundled Node.js helper.
- **Checkbox deletion** with select-all / clear-all, search by title / session id / working directory, and a details panel on the right.
- **Deep clean** (on by default, can be turned off):
  - delete the session directory `sessions/<project>/<session-id>/`
  - delete the projection cache `storages/session_projcache/sessions/<session-id>.json`
  - remove the session from `workspace.json` (`archivedSessionIds`, `pinnedSessionIds`, workspace `sessionIds`)
  - delete attachment objects `attachments/v1/objects/xx/<sha256>` (and `file-objects` / `files` aliases) and their `cache/attachments/request-images` variants, but **only when no surviving session references them**
  - update the `llm-deepseek/files-v3.json` index
- **Child sessions**: sessions whose `parentSession` points at a selected conversation are listed and removed together.
- **Running check** before deletion, with an option to force-close DeepSeek Harness.
- **Backup and rollback**: `workspace.json`, `files-v3.json` and a `delete.log` are backed up before deletion; a failed `workspace.json` write restores the backup.

## Local data layout

| Data | Location |
| --- | --- |
| Archive index | `storages/workspace.json` → `global.archivedSessionIds` |
| Session logs | `sessions/<project>/<session-id>/session.v4.jsonl.zstd` (concatenated zstd frames) |
| Projection cache | `storages/session_projcache/sessions/<session-id>.json` |
| Attachment objects | `attachments/v1/objects/<first 2 hex>/<sha256>` (read-only on Windows) |
| Request image cache | `cache/attachments/request-images/<first 2 hex>/<variantId>` |
| Files API index | `llm-deepseek/files-v3.json` |

Without Node.js the tool still enumerates sessions and can delete logs and index entries, but titles, attachment counts and orphan attachment cleaning are unavailable.

## Run

Double-click `DSHArchiveManager.exe`. It reads `%USERPROFILE%\.dsh` (or `DSH_HOME`); use **更改数据目录** to pick another root.

Tick the circular checkboxes (or 全选 / 取消全选), press **删除所选…**, review the summary, then confirm with **删除**. The **深度清理** switch controls attachment/cache cleanup.

## Build

Requirements: Qt 6.8.3 (msvc2022_64), MSVC v143, Windows 10/11 SDK.

```powershell
.\build.ps1
```

The script auto-detects Qt (`QTDIR` or common install paths), MSVC (`vswhere` or `MSVC_TOOLS`) and Node.js (or `DSH_NODE`), builds `cliaudit` and the GUI, deploys with `windeployqt`, copies the icon and scanner helper, and bundles a private Node.js runtime. Use `.\build.ps1 -SkipDeploy -SkipCli` to rebuild only the EXE.

## Repository layout

```text
DSHArchiveManager.pro       qmake project
app.rc / app.ico            icon resources
build.ps1                   build + deploy script
src/
  dshstore.h/.cpp           scan, delete plan, execution, rollback
  mainwindow.h/.cpp         Qt UI (MainWindow, SwitchButton, CheckCircle)
  main.cpp                  entry point
  cliaudit.cpp              headless self-test: cliaudit --data <home> --scan|--clean
  helper/dsh_inspect.js     zstd frame scanning + attachment reference extraction
cli/cliaudit.pro            cliaudit project
docs/screenshot.png         UI screenshot
```

## Notes

- Deep cleaning is irreversible. The confirmation dialog lists the number and size of logs, orphan attachments and image cache files to be removed.
- Workspace source files and other files are never touched.
- If any session log fails to decode, attachment cleanup is skipped to avoid removing shared objects.
- No telemetry, auto-update or network upload.

## License

[MIT](LICENSE)
