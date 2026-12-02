# 更新 CrossDesk Custom

[返回首页](../README_ZH.md) · [设置与更新](USER_GUIDE.md#settings) · [签名说明](../.github/signing/README.md)

桌面端会在启动时检查更新，之后每 6 小时检查一次；失败后按 5、30、60 分钟重试。也可以在 **主菜单 → 关于 → 检查更新** 手动触发。

## 更新来源

客户端从本仓库最新 Release 获取清单：

```text
https://github.com/Mystyan/crossdesk-custom/releases/latest/download/version.json
```

清单中的 `downloads` 按平台给出安装包地址、文件名、大小和 SHA-256。桌面端只接受本仓库 Release 的下载地址。

## 桌面端安装流程

1. 手动检查或自动发现新版本后，关于页的 **检查更新** 按钮会变为 **查看**；点击后打开更新说明，再点击 **下载** 并确认。
2. 程序在后台下载对应平台的安装包，更新对话框显示进度。
3. 下载完成后校验文件大小和 SHA-256；校验失败不会启动安装程序。
4. 校验通过后启动系统安装程序，CrossDesk 随即退出。
5. 按系统提示完成安装并重新打开客户端。

Windows 安装程序会关闭仍在运行的 CrossDesk；macOS 使用系统 Installer 安装 PKG；Linux 调用系统软件包安装器打开 DEB。安装过程会中断当前远程连接。

## 需要手动下载的情况

- 便携版（Windows portable zip）。
- 当前安装位置不受应用内安装支持。
- 清单中没有对应平台的资产，或缺少 `size` / `sha256`。
- 下载或校验失败，且重试无效。
- macOS / iOS / 鸿蒙未签名或签名不受系统信任。

此时点击 **下载** 会打开 Release 资产地址；也可以从 [Releases](https://github.com/Mystyan/crossdesk-custom/releases) 手动下载完整安装包。

## 各平台行为

| 平台 | 更新方式 |
| --- | --- |
| Windows 安装版 | 应用内下载并启动 NSIS 安装包，需要管理员授权 |
| Windows 便携版 | 手动下载新的 portable zip |
| macOS | 应用内下载 PKG 并打开系统 Installer；当前为 ad-hoc 签名、未公证 |
| Linux | 应用内下载 DEB 并调用 `xdg-open` 打开系统软件包安装器 |
| Android | 关于页按钮从 **检查更新** 变为 **查看**，弹窗展示版本、发布日期和更新内容，点击 **下载** 打开 APK 资产地址；APK 使用固定项目密钥签名 |
| iOS | 本地更新检查仍指向 App Store；本定制版只能从 Release 下载后自行签名安装 |
| 鸿蒙 | 显示新版本并跳转 Release；需要自行构建并签名 HAP |

## 版本比较规则

- 先比较数字版本 `major.minor.patch`，再比较补丁号（`patch` 或版本字符串中的 `-<patch>-`）。
- 仅构建日期不同不视为新版本。
- 因此同一基础版本的新构建需要使用递增的补丁号，例如 `v1.7.8-1-20261201`、`v1.7.8-2-20261201`。
- 发布清单中的 `latest_version` 必须与安装包完整版本一致。
- 客户端内的当前版本同样要带补丁号：Android 的 `versionName` 由发布脚本生成为 `1.7.8-4`，桌面端使用完整的 `v1.7.8-4-20261202`。缺少补丁号的安装包会被判定为旧版本。

## 发布流程

1. 用 `python3 scripts/version.py set client <版本>` 升级客户端版本并推送 `main`。
2. [build.yml](../.github/workflows/build.yml) 检测到版本变化后自动完成：
   - 构建全平台产物（桌面、Android、iOS、CLI/MCP）；
   - 创建 `custom-v<版本>-<日期>` 标签（同一天多次发布自动递增补丁号）；
   - 统一改名为 `CrossDesk-v<版本>-<平台>`；
   - 生成 `SHA256SUMS` 与 `version.json`；
   - 创建并立即发布 GitHub Release。
3. 发布后 `releases/latest/download/version.json` 即指向新清单。

也可以直接推送 `custom-v*` 标签按指定版本构建并发布。未修改客户端版本的普通推送只构建变更涉及的平台，不创建 Release。手动运行 `Build and Release` 时勾选 `publish` 可强制发布。

## 失败处理

| 现象 | 处理方法 |
| --- | --- |
| 无法获取清单 | 检查网络和 GitHub 可达性；客户端会自动重试 |
| 下载或校验失败 | 重试，或从 Release 手动下载完整安装包 |
| 安装程序未启动 | 手动运行下载的安装包；Linux 检查 `xdg-open` 与软件包安装器 |
| 安装后未自动打开 | 手动启动 CrossDesk，并在“关于”中确认版本 |
| 更新后锁屏输入不可用 | 确认 Windows 主程序、服务和辅助程序来自同一版本 |
| 一直提示同一版本 | 确认发布清单的 `latest_version` 已递增补丁号，而不是只改日期 |
| Android 安装最新补丁后仍提示更新 | 安装包的 `versionName` 缺少补丁号；需安装由当前发布脚本构建的 `1.7.8-<patch>` 安装包 |

安装失败不会自动回滚。不要只替换一个可执行文件，应使用完整安装包修复。仍无法恢复时，通过 **反馈与建议 → 导出诊断日志** 提交问题，附上更新前后版本和错误信息。

## 签名与旧升级通道

- Windows 安装包与可执行文件使用固定自签名证书；Android 使用固定项目密钥；macOS 为 ad-hoc 签名。详见 [签名材料说明](../.github/signing/README.md)。
- `apps/desktop/src/updater` 中仍保留上游的 Ed25519 签名升级通道，但本定制构建没有配置 `CROSSDESK_UPDATE_PUBLIC_KEY`，因此不会启用该通道。
- 构建参数说明见 [构建指南](BUILD.md#update-public-key)。

## 验证

```sh
xmake b update_checker_test version_checker_test
xmake r update_checker_test
xmake r version_checker_test
python3 -m unittest discover -s .github/scripts -p test_update_version_manifest.py
```

发布前应在各平台的隔离安装环境验证：下载、SHA-256 校验、安装程序启动、安装失败恢复和升级后的版本确认。
