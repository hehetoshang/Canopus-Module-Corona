# Corona 0.3.6 手环 10 资源管理预览版

目标为小米手环 10 国行 3.1.28，对应 Canopus target `xiaomi-band-10-3.1.28`。上游源码为 AGPL-3.0，基线提交 `8c7a8bf9b605e6a8fcb4fcbf6359120527dbcf6d`。 [Corona 官方源码](https://github.com/AstralSightStudios/Canopus-Module-Corona/tree/8c7a8bf9b605e6a8fcb4fcbf6359120527dbcf6d)

预览版使用手环 10 的 LVGL v8 管理器接口，提供资源列表、详情和手动启停接收。接收关闭是启动默认值，接收器复用 Corona 的 CanopusConnect 和 CRPack 登记流程。「刷新状态」更新接收百分比，Canopus R7 及更新版本同时显示进度条。手机端连接、接收和显示效果仍待真机验收。

系统主题、字体、图标、日历和背景替换仍待 3.1.28 固件接口适配。应用入口在 Canopus 管理器的模块详情页，桌面启动器入口待单独适配。模块 ID 为 `corona`，本地包版本为 `0.3.6`、版本号为 9，资源保存在 `/data/canopus/m.corona/`。

旧包 0.3.4 缺少 Canopus 要求的 `prepare` 和 `query` 回调。模块可以先安装到注册表，随后在启动时注册失败，详情页显示 `err -1`。新版补齐回调，并保留构造器重新链接，减少应用代码和加载所需内存。

## 安装

1. 在手环上先运行 Canopus Installer R9。
2. 用 AstroBox 的普通表盘安装方式导入 `ci-module-installer-corona.v9.bin`。切到「Corona 手环10 轻量版」。已经安装旧包时应显示「更新已提交」。
3. 如果 `corona` 尚未启用，先在管理器启用。重启手环并运行 R9，进入管理器 → 模块 → corona，确认版本为 9，再点「打开界面」。
4. 从「资源传输」手动开启接收，再用能连接该手环的 Corona 发送端发送测试资源。在接收时点「刷新状态」查看百分比和进度条。

## 构建与校验

构建使用 Canopus 手环 10 分支的 3.1.28 目标和模块安装适配。将下方的 `/path/to/Canopus` 替换为该分支的本地检出路径。[Canopus R9 分支](https://github.com/hehetoshang/Canopus/tree/band10-3.1.28-r9)

从本目录运行 Python 3.11 或更新版本。Windows 上可用 `--cc` 和 `--ld` 指定完整的 `clang.exe`、`ld.lld.exe` 路径。

```bash
python3 scripts/build-band10.py --canopus-root /path/to/Canopus
```

构建脚本使用 `Canopus.band10.toml`，移除无引用代码和 C 异常索引，合并普通 ELF 段并检查构造器。通过目标 ELF 校验后，生成 `dist/corona-0.3.6-band10-preview.canopus` 和 `dist/installer/xiaomi-band-10/`。

表盘打包使用工作区中的 `_analysis/pack_watchface.py` 和配套模板、预览资源。有这些文件时，从工作区根目录执行下列命令。

```bash
python3 _analysis/pack_watchface.py \
  --dir _analysis/modules/corona/dist/installer/xiaomi-band-10 \
  --out dist/ci-module-installer-corona.v9.bin \
  --name "Corona 手环10 轻量版" --id 000000038 --dirname canopus-corona
```

- 两个交付包的 ELF 和 CMI2 逐字节一致，回执绑定精确固件指纹与版本号 9。ELF 为 72,932 字节，含 16 个段头。可移植加载器宿主夹具通过分配、重定位和构造器分发检查，实际分配图像 48,672 字节。
- 模块归档和表盘结构通过校验。`tests/test_band10_receiver.c` 覆盖新旧管理器的空闲状态、进度刷新、取消和停止接收。

| 交付文件 | SHA-256 |
| --- | --- |
| `ci-module-installer-corona.v9.bin` | `4945d29c791b7c3d417e6f39c4188aaf534591e0442438203c743c72d702fb80` |
| `corona-0.3.6-band10-preview.canopus` | `6371a62907f5660db4e95fb9025d964211d605db9a62e24d8d1b57182aa2f915` |
