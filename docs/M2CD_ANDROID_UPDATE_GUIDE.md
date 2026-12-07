# M2-C + M2-D Android 手机端更新指南

> **历史交付说明：** 下文步骤和 15 项测试计数对应初始 M2-C/M2-D 更新包。该初始实现的 GitHub Actions Run #23 已在 Ubuntu、Windows、macOS 全部通过。当前仓库已增加 `moov` 实际结构验证、`dinf`/`dref` 本地引用校验和独立真实 MP4 向量，当前本地测试计数为 16/16，当前修订版 CI 待重新运行；不要再使用下文的旧 ZIP 工作流覆盖当前源码。

## 交付内容

- 源码更新包：`CopyACGN-Media-Engine-m2cd-update.zip`
- 更新工作流：`.github/workflows/unpack-m2cd.yml`
- 目标库版本：0.6.0
- C ABI：2，保持兼容，只追加 API
- 提交信息：`feat: parse ISO BMFF metadata and sample tables`

不要解压 ZIP 后逐个上传源码。更新 Action 会在 GitHub Runner 中安全校验并应用固定文件清单。

## 第一步：通过 GitHub 网页创建工作流

1. 在手机浏览器打开 `scandium0000/CopyACGN-Media-Engine` 仓库，并确认位于 `main` 分支。
2. 选择 **Add file → Create new file**。
3. 文件名填写：`.github/workflows/unpack-m2cd.yml`。
4. 将交付的 `unpack-m2cd.yml` 完整内容粘贴进去，不要修改缩进。
5. 选择 **Commit changes**，直接提交到 `main`。

ZIP 中不包含 `.github`，因此更新包不能覆盖这个工作流或任何已有 CI。

## 第二步：上传源码 ZIP

1. 返回仓库根目录，选择 **Add file → Upload files**。
2. 上传 `CopyACGN-Media-Engine-m2cd-update.zip`，保持文件名不变，并直接放在仓库根目录。
3. 提交到 `main`。
4. 上传 ZIP 本身可能触发一次旧代码 CI；这次运行不是 M2-C/M2-D 验收结果。

## 第三步：运行更新 Action

1. 打开 **Actions**。
2. 选择 **Unpack CME M2-C and M2-D Update**。
3. 选择 **Run workflow**，分支使用 `main`。
4. 等待以下步骤完成：
   - ZIP 路径、类型、重复项、数量和解压体积检查。
   - 固定更新清单完整性和白名单检查。
   - Release 配置、构建、15 项 CTest。
   - ASan + UBSan 配置、构建、15 项 CTest。
   - `git diff --check` 和暂存内容检查。
   - 源码、测试、版本与文档一起提交并推送。

只有上述构建和测试全部成功，Action 才会提交源码。若失败，不要通过关闭测试、删除旧测试或放宽检查来制造成功；保留失败日志用于修正。

## 第四步：检查真正的三平台 CI

更新 Action 推送后会自动触发仓库原有 **CI** 工作流。请针对提交 `feat: parse ISO BMFF metadata and sample tables` 检查：

- Ubuntu：15/15。
- Windows：15/15。
- macOS：15/15。
- 合计：45/45 次测试执行。

更新 Action 自身的 Ubuntu 通过不代表三平台通过。若 macOS Runner 长时间排队，可先区分调度等待与实际编译/测试失败，不要仅因一次调度问题重构 CI。

## 本地验证记录

交付前在 Linux GCC 环境完成：

- 严格警告选项下直接编译并运行：15/15。
- ASan + UBSan：15/15。
- 真实 CMake Release 配置与构建：成功。
- 真实 CTest：15/15。
- C++ 测试按 C++20 编译；所有 C API 测试调用代码按 C11 编译。
- 旧 M1、M2-A、M2-B 的 11 个测试目标全部保留并通过。

这些记录只代表本地验证，不代表 GitHub 三平台验收。

## 当前未解决或不在本阶段的事项

- 尚未取得本次提交的 Ubuntu、Windows、macOS GitHub Actions 结果。
- 尚未加入独立真实媒体向量和大规模差分解析验证。
- 不支持 `stz2`、`stss`、Edit List、外部 Data Reference 解析、Fragmented MP4、加密、编码配置解析、Codec Decode 或 Playback。
- Packet 使用原始媒体时间线，未应用 Edit List；关键帧标志不会被推断。
- 本地没有执行 Windows 或 macOS 编译，必须以实际 CI 为准。

只有三平台 CI 全部通过并复核后，才能把 M2-C 和 M2-D 标记为正式验收通过。
