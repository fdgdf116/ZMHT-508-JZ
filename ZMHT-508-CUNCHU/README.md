# ZMHT-508-CUNCHU 变更说明

## 分支说明

- `main`：当前版本，包含扩展后的遥测能力
- `telemetry-v1-c1d658a`：旧版遥测维护分支，对应提交 `c1d658a`
- `telemetry-v1-c1d658a` 中 `0x0700` 遥测仅返回 3 项：EMMC 总容量、MMC 剩余容量、SSD 容量

## 2026-04-02

- 现已增加遥测功能
- 返回 EMMC 总容量
- 返回 MMC 剩余容量
- 返回 SSD 容量
- 返回 SSD 剩余容量
- 返回 PL 温度

## 2026-04-22

- 回放链路支持按范围控制：`start_mb`（起始地址）+ `size_mb`（回放大小）
- `0x0201` 回放命令兼容两种格式：
- 旧格式：`[mask][size_mb][file_path]`
- 新格式：`[mask][size_mb][start_mb][file_path]`
- `ModeManager::StartReplay` 增加起始偏移处理：`offset_mb -> start_bd_index`
- 回放大小按文件剩余 BD 自动裁剪，避免超范围读取
- 修复回放命令 payload 边界检查，防止异常包导致越界访问风险
- 增加 `replay_size` 溢出与返回值检查，避免使用无效参数启动回放
- 增加 `replay_->Start()` 失败处理，确保状态与文件句柄一致
- 回放线程共享状态改为原子变量（`is_replay_`、`is_preview_`、`replay_size_`），降低并发竞争风险

### 编译产物

- 可执行文件：`aserver`
- 同步文件：`source/zmht_508_20260422.elf`
