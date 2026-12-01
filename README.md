# STM32 DHT22 温湿度显示

基于 STM32F103C8（Blue Pill）、STM32Cube HAL 和 128×64 SSD1306 I²C OLED。
原有动画已替换为“温度 / 湿度”界面，显示一位小数、摄氏度和相对湿度百分比。

## 开发平台与工具链

| 项目 | 使用的环境 / 工具 | 说明 |
| --- | --- | --- |
| 开发系统 | Windows | 以下安装与烧录说明以 Windows 为例 |
| 编辑器 | Visual Studio Code（VS Code） | 用于编辑代码及运行 PlatformIO 任务 |
| 项目管理与构建 | PlatformIO IDE / PlatformIO Core | 管理开发板、框架、交叉编译工具链和烧录工具 |
| 嵌入式平台 | PlatformIO ST STM32（`ststm32`） | 对应项目中的 `platform` 配置 |
| 目标开发板 | STM32F103C8T6 / Blue Pill（`bluepill_f103c8`） | ARM Cortex-M3，项目配置系统时钟为 64MHz |
| 软件框架 | STM32Cube HAL（`stm32cube`） | 使用 STM32F1 HAL 与 CMSIS，不使用 Arduino 框架 |
| 编程语言 | C | 主程序、DHT22 和 OLED 驱动均为 C 代码 |
| 交叉编译器 | GNU Arm Embedded Toolchain，`arm-none-eabi-gcc` | 由 PlatformIO 的 `toolchain-gccarmnoneeabi` 工具包提供，不是桌面端 GCC / MSVC |
| 烧录器 / 调试器 | ST-Link（SWD） | `upload_protocol` 和 `debug_tool` 均为 `stlink`，通常由 PlatformIO 配套的 OpenOCD 完成烧录与调试 |

### VS Code 插件

- **PlatformIO IDE**（扩展 ID：`platformio.platformio-ide`）：本项目的开发入口，提供 Build、Upload、Debug 等功能；项目已将其列为推荐扩展。
- **C/C++**（Microsoft，扩展 ID：`ms-vscode.cpptools`）：提供 C/C++ 代码补全、跳转和调试支持，可配合 PlatformIO 使用。
- 不需要额外安装 Arduino 插件、Keil MDK 或 STM32CubeIDE；不需要单独安装 DHT22 / SSD1306 第三方库。

### 环境准备

1. 安装 VS Code，在扩展面板搜索并安装 **PlatformIO IDE**，按提示完成初始化；按需安装上述 **C/C++** 扩展。
2. 在 VS Code 中打开包含 [platformio.ini](platformio.ini) 的项目根目录，而不是只打开单个源文件。
3. 首次构建时保持联网，由 PlatformIO 自动下载 ST STM32 平台、STM32CubeF1 框架、ARM GCC 及相关工具。
4. Windows 下连接 ST-Link 后，确认系统已正确识别设备；无法识别时安装 ST 官方 ST-Link USB 驱动。
5. 在 PlatformIO 中选择 `bluepill_f103c8`，执行 **Build**；连接好开发板后执行 **Upload**。

具体构建参数以 [platformio.ini](platformio.ini) 为准。目前未锁定 ST STM32 平台、框架或编译器版本，
不同时间首次安装时解析到的版本可能不同。实际版本可在 PlatformIO 的构建输出中查看；
迁移电脑后应让 PlatformIO 重新生成代码索引配置，不要沿用其他电脑的绝对工具链路径。

## 接线

| DHT22 模块 | STM32 |
| --- | --- |
| `+` / VCC | **3.3V** |
| `-` / GND | **GND** |
| OUT / DATA | **PB9 / B9** |

DATA 与 **3.3V** 之间需要 **4.7kΩ～10kΩ 上拉电阻**。三针模块如果已自带上拉，
无需重复添加。程序也启用内部弱上拉，但它不能可靠替代外部上拉；不要把 DATA 上拉到 5V。
使用短线并共地，供电不稳定时可在传感器 VCC/GND 附近增加 100nF 去耦电容。

原有 OLED 接线保持不变：

| OLED | STM32 |
| --- | --- |
| VCC | 3.3V |
| GND | GND |
| SCL | PB6 / B6 |
| SDA | PB7 / B7 |

屏幕驱动自动尝试 I²C 地址 `0x3C` 和 `0x3D`，针对 SSD1306 128×64。
PB9 是 DHT22 的单总线 GPIO，不是 OLED 的 I²C 数据线。

## 运行与提示

- 上电后先显示 `STARTING...`，约 2.1 秒后开始读取。
- 两次采样至少间隔 2.1 秒，失败重试也遵守该间隔，不要提高到每秒读取。
- 正常时显示例如：温度 **25.3 °C**、湿度 **60.8 %**，底部显示 `OK / 2.1S`。
- 支持负温度（包括 −0.5 °C）；校验通过且温度在 −40.0～80.0 °C、湿度在
  0.0～100.0 % 范围内才显示新数值。
- 读取失败时显示 `--.-`，不把上一次数据当作当前数据；后续成功会自动恢复。
- OLED 通信失败会定期重新初始化，不会阻止 DHT22 继续采样。

| 屏幕状态 | 排查建议 |
| --- | --- |
| `NO SENSOR / PB9` | 检查传感器供电、共地、DATA 是否接到 PB9，以及型号是否为 DHT22/AM2302 |
| `DATA STUCK LOW` | 检查 DATA 是否接地短路、缺少上拉或传感器供电异常 |
| `DATA TIMEOUT` | 检查接触、线长和上拉电阻 |
| `CHECKSUM ERROR` | 检查干扰、供电稳定性和上拉电阻 |
| `DATA RANGE ERROR` | 收到的数据超出 DHT22 范围，检查传感器型号和信号质量 |

## 编译与烧录

在 PlatformIO 中选择 `bluepill_f103c8` 环境，使用 **Build** 编译。
接好 ST-Link 的 SWDIO、SWCLK、GND 及板卡供电后，使用 **Upload** 烧录。
烧录后等待约 2 秒，观察温湿度是否显示；软件编译通过不等于已经完成实物验证。

## 实现说明

- [src/dht22.c](src/dht22.c)：PB9 通信、超时、校验和、符号位解析与采样间隔。
- [include/dht22.h](include/dht22.h)：读取接口和以十分之一为单位的数据结构。
- [src/main.c](src/main.c)：时钟、OLED 驱动、中文标签和数值显示。
- [platformio.ini](platformio.ini)：STM32Cube、64MHz 时钟声明和 ST-Link 配置。

系统时钟使用内部 HSI 经 PLL 得到 64MHz，不依赖外部晶振。APB1 为 32MHz，
**TIM2 被 DHT22 独占**，其时钟为 64MHz，分频后提供 1MHz 微秒计数。
接收数据期间最多约 6ms 屏蔽中断，所有退出路径均恢复原中断状态；HAL 毫秒计时会
少计几个 tick，因此不能把它作为精确墙钟。采样间隔只会因此略微变长，不会缩短。
不使用浮点格式化，不需要 Arduino 框架或额外传感器库。
