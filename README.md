# China RVSM Flight Levels

X-Plane 12 插件：当模拟机在中国飞行情报区内飞行时，自动显示《中国 RVSM 飞行高度层配备表》；按真航迹选择方向列、按气压高度高亮对应层，并给出高度层合规提醒与 MCP 选择高度对照。面板可拖动、可缩放、可关闭，也可随时从菜单手动调出。

[![Build and Release](https://github.com/Enderman112/xplane-china-rvsm/actions/workflows/release.yml/badge.svg)](https://github.com/Enderman112/xplane-china-rvsm/actions/workflows/release.yml)

![面板预览](docs/preview.png)

## 功能

- **自动显示**：进入中国九大飞行情报区（ZBPE 北京、ZLHW 兰州、ZWUQ 乌鲁木齐、ZPKM 昆明、ZGZU 广州、ZHWH 武汉、ZSHA 上海、ZYSH 沈阳、ZJSA 三亚）且离地高度大于 12 m 时，自动弹出面板。
- **不打扰**：自动弹出后，如果手动关闭（右上角 × 或菜单），本次进入中国空域期间不再自动弹出；离开中国空域后状态重置，下次进入会再次自动显示。手动打开的面板在离开时不会被自动关闭。
- **手动调用**：Plugins 菜单中只有一行“中国 RVSM”，鼠标悬停展开子菜单（显示/隐藏高度层表、过渡高度与自动弹出设置）；也可把命令 ChinaRVSM/toggle 绑定到键盘快捷键。
- **拖动与缩放**：拖标题栏移动面板；点标题栏右侧的 − / + 按钮以面板中心为锚点缩放，范围 75%–160%。面板只占自身矩形区域，点面板外的座舱不会受影响。
- **实时高亮**：地速大于 5 m/s 时按真航迹选择 000°–179° 或 180°–359° 列，否则回退真航向；当前气压高度与当前方向某一配备层相差不超过 150 m 时高亮该行。若当前高度不是该方向的配备层（例如西向飞行却在 10700 m），不会误高亮。
- **高度层提醒**：当前高度不在本方向配备层时，标题栏显示琥珀色提示，例如“! NOT WEST 10698m UP11000+302 DN10400-298”，给出最近的上/下可用层及差值；高度低于 8900 m 或高于 12500 m 时提示“OUTSIDE RVSM”。
- **MCP 对照**：自动驾驶选择高度落在表内时，对应行画琥珀色边框，页脚显示“SEL xxxxx ft”。
- **STD/QNH**：点状态行的 [STD]/[QNH] 可切换显示座舱高度或气压高度；高度层判定始终使用气压高度。
- **过渡高度**：设置里可手动填写 TA/TL（米，300 m 步进，0 = 关闭）；也可以分别输入**起飞机场**和**降落机场** ICAO，插件会从导航数据 Custom Data/earth_aptmeta.dat（缺失时用 X-Plane 自带副本）读取机场的过渡高度/过渡高度层。爬升阶段用起飞机场 TA 切 STD，下降阶段用降落机场 TL 切 QNH；输入为空或查不到时回退手动值。勾选“自动切换 QNH/STD”后生效，手动点 [STD]/[QNH] 会关闭自动切换。
- **设置面板**：标题栏齿轮或 Plugins 子菜单打开；可调自动弹出高度阈值（0–12500 m，0 = 任意高度）、TA/TL 和机场 ICAO，设置保存到 Output/preferences/ChinaRVSM.cfg。
- **面板信息**：真航向、真航迹、气压高度/座舱高度（米/英尺）、STD/QNH、适用航线角范围、当前 FIR 代码、AUTO/MANUAL 状态、SEL 高度。
- 完全离线：高度层、FIR 边界与面板贴图均已嵌入 mac.xpl，不依赖插件目录下的外部文件。
- 完全离线：高度层、FIR 边界与面板贴图均嵌入插件二进制（mac.xpl / win.xpl / lin.xpl），不依赖插件目录下的外部文件。

## 高度层数据

数据来自中国民用航空局咨询通告 **AC-91-FS-2017-007R1《缩小垂直间隔（RVSM）空域的运行要求》附件 3**：

- 航线角 000°–179°：22 层，14900 m / 48900 ft 至 900 m / 3000 ft；
- 航线角 180°–359°：23 层，15500 m / 50900 ft 至 600 m / 2000 ft；
- 8900–12500 m 为 RVSM 空域（FL291–FL411），12500 m 以上按 600 m 间隔；
- 英尺值为通告中的官方换算值，包含 41100、43000 等非整千值，未做二次取整；
- 通告表注：管制员以米制发布高度层指令，机组按表换算英制高度层飞行。本插件仅用于模拟飞行参考。

## 空域数据

- 中国 AIP **ENR 2.1.1**（飞行情报区水平范围）与 **ENR 2.1.2**（中国飞行情报区图），EFF 2023-12-27 / 2024-12-10；
- FIR 边界中的国界段使用 Natural Earth 1:10m 国界数据补全，并简化为 0.01° 多边形，仅供离线位置判定；
- 香港（VHHK）与台北（RCAA）FIR 使用英尺制运行，不属于中国米制 RVSM 空域，未纳入自动判定；因此港澳台及境外不会触发自动显示；
- 数据仅用于模拟飞行，不得用于真实导航。

## 构建与安装

要求：CMake 3.20+、X-Plane 12、X-Plane SDK 4.3+，以及各平台编译工具链（macOS：Xcode Command Line Tools；Windows：Visual Studio 2022；Linux：GCC/Clang + OpenGL 开发包）。

GitHub Actions 会在 macOS、Windows、Linux 上自动构建；推送 `v*` 标签时还会创建 GitHub Release，上传三个平台的 zip。

### CMake（推荐，三平台通用）

```bash
# 从 X-Plane 官方下载并解压 SDK
curl -fL -o XPSDK430.zip \
  https://developer.x-plane.com/wp-content/uploads/2026/02/XPSDK430.zip
unzip -q XPSDK430.zip -d sdk

cmake -S . -B build -DXP_SDK="$PWD/sdk/SDK" -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel 4
ctest --test-dir build -C Release --output-on-failure
cmake --install build --config Release --prefix dist
```

Windows 上把 `-DXP_SDK="$PWD/sdk/SDK"` 换成 `-DXP_SDK="%CD%\sdk\SDK"`，其余命令相同。产物位于 `build/dist/` 或 `dist/`：

- macOS：`mac.xpl`（universal，arm64 + x86_64）
- Windows：`win.xpl`
- Linux：`lin.xpl`

安装时把对应平台的 .xpl 放进：

```
<X-Plane 12>/Resources/plugins/ChinaRVSM/
└── mac.xpl   # 或 win.xpl / lin.xpl
```

### macOS 快速构建/本地安装

macOS 仍保留原有脚本，默认编译、跑测试并安装到本机 X-Plane：

```bash
./build.sh                 # 编译 + 离线逻辑测试 + 安装
INSTALL=0 ./build.sh       # 只编译和测试
XP_ROOT="/path/to/X-Plane 12" ./build.sh
XP_SDK="/path/to/SDK" ./build.sh
```

启动 X-Plane 后插件自动加载。macOS 构建会做 ad-hoc 签名；若 X-Plane 仍提示未签名，可在“隐私与安全性”中允许，或执行 `codesign --force --sign - mac.xpl`。

### 发布

```bash
git tag v1.0.0
git push origin v1.0.0
```

工作流会构建三平台并发布 `ChinaRVSM-v1.0.0-macos.zip`、`-windows.zip`、`-linux.zip`，每个 zip 内是可直接放入 `Resources/plugins/` 的 `ChinaRVSM/` 文件夹。

## 开发

- src/plugin.cpp：窗口、OpenGL 绘制、数据读取、自动状态机粘合；
- src/airspace.cpp/.h + airspace_data.h：9 个 FIR 多边形的点在多边形内判定；
- src/state.h：与 X-Plane 解耦的自动显示状态机；
- src/rvsm_table_data.h：高度层数据；
- src/ascii_font_data.h + data/ascii.png：ASCII/度数符号图集，用于绘制动态文字；
- src/assets_embedded.h：由 gen_embedded.py 生成的 PNG 字节数组，运行时直接解码，避免插件路径问题；
 - CMakeLists.txt：三平台构建、产物命名与离线测试；
 - .github/workflows/release.yml：三平台 CI 与标签发布；
- tools/gen_assets.py：生成 table.png、ascii.png、settings.png 与两个头文件（需 macOS 系统中文字体）；
- tools/gen_embedded.py：把 table.png/ascii.png/settings.png 嵌入为 assets_embedded.h；
- tools/gen_airspace.py：从 FIR 边界数据生成 airspace_data.h；
- tools/preview_panel.py：离线合成面板与设置卡预览（docs/preview.png、docs/settings_preview.png）；
- tests/test_logic.cpp：FIR 判定与自动状态机测试。

## 已知限制

- 表格按航线角编排，插件用真航迹（地速不足时回退真航向）近似；不读取飞行计划中的航线角。
- 高度优先读取座舱高度表 sim/cockpit2/gauges/indicators/altitude_ft_pilot；该值不可用时回退到 sim/flightmodel2/position/pressure_altitude。旁边的小字显示 STD 或 QNH。
- 自动显示条件是“在中国 FIR 内且离地”，不额外限制在 RVSM 高度带内；低空时表格同样可用。
- 自动 QNH/STD 切换只根据高度与 TA/TL 判断，不模拟具体机型的座舱逻辑。
- 爬升/下降阶段用垂直速度（约 ±200 fpm）判断，平飞时保持上一次阶段；垂直速度噪声大时可能误判，可手动切换 [STD]/[QNH]。
- 输入机场后，直接点 TA/TL 的 −/+ 会清空机场输入并回到手动值，避免“看起来在调但实际用机场数据”的歧义。
- FIR 边界为简化多边形，边界附近（约 1 km 量级）可能有判定误差。
- X-Plane 12 在 macOS 上通常不会把触控板滚动作为鼠标滚轮事件送给插件窗口，因此缩放以标题栏按钮为准；若系统/鼠标驱动能送来 wheel 事件，插件也会处理。

## License

MIT，见 LICENSE。AIP 数据版权归中国民用航空局；Natural Earth 数据为公有领域。
