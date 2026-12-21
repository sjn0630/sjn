# STM32 监控终端（指南者 STM32F103VET6 + FreeRTOS V11.3.1 + ILI9341）改动说明

> 面向 C 语言初学者的大白话说明。本工程已直接写入 **`C:\abcde\Demo_Code`**，并用你电脑上的 Keil 实际编译通过（0 Error / 0 Warning）。

---

## 一、工程位置与本次做了什么

- 原来的工程在 **`C:\abcde\Demo_Code`**（截图里 FlyMcu 的 `abcde\Demo_Code\Output` 就是它）。之前的说明误以为工程不存在而在工作目录另建了一份，现在已改为**直接修改原工程**：
  - User 里旧的驱动文件（`main.c`、`lcd.c/h`、`tpad.c/h`、`rtc.c/h`、`dht11.c/h`、`xpt2046.c/h`、`font816.c/h`、旧 `FreeRTOSConfig.h`）已原样移到
    `C:\abcde\Demo_Code\User\_backup_before_ui_20261221\`，随时可以拷回去；
  - 新的模块以 `bsp_*.c/h` + `app_ctrl.c/h` + `app_ui.c/h` + 新 `main.c` 放入 `C:\abcde\Demo_Code\User\`；
  - Keil 工程 `C:\abcde\Demo_Code\Project\RVMDK（uv4）\iSO-STM32.uvprojx` 已更新，旧工程文件另存为 `iSO-STM32.uvprojx.bak_20261221_UI前`。
- 这份工程沿用了你原来的架构和习惯：`User/`、`Libraries/`、`FreeRTOS/`、`Project/RVMDK（uv4）/` 分层，`main.c` 建任务，`FreeRTOS` 内核 V11.3.1，`Output\` 输出 `Hex_ZH.hex`。
- **打开方式**：双击 `C:\abcde\Demo_Code\Project\RVMDK（uv4）\iSO-STM32.uvprojx`。
  ⚠ 你截图时 Keil 里那个窗口是在工程更新（19:19）之前打开的，里面还是旧的工程树。**在 Keil 里把工程关掉重新打开**（菜单 Project → Close Project，再 Open Project；或直接关掉 Keil 窗口重新双击 uvprojx），就能看到新增的 13 个源文件和 5 个库文件。如果 Keil 问“文件已在磁盘上修改，是否重新加载”，请选**重新加载 / Reload**，不要保存旧内容。
- 一条命令搞定编译与下载：Keil 里按 **F7**（Rebuild）→ 生成 `Output\Hex_ZH.hex` → FlyMcu 选择这个 hex 下载。
- 界面预览（用和代码完全相同的坐标、字库在电脑上模拟画的）：`C:\abcde\Demo_Code\Docs\ui_preview.png`。

---

## 二、文件对照表（全部在 `C:\abcde\Demo_Code\User\`）

| 文件 | 作用 | 状态 |
|---|---|---|
| `main.c` | 初始化各外设 → 创建 6 个任务 → 启动调度器；`KEY_Init()` 放最后，保证 EXTI 中断不会在 RTOS 启动前触发 | 新增/替换 |
| `FreeRTOSConfig.h` | FreeRTOS V11.3.1 配置：1 kHz 节拍、12 KB 堆（heap_4）、4 位抢占优先级、3 个中断入口名称映射到 `port.c` | 替换（旧的已备份） |
| `stm32f10x_it.c/.h` | 保留原文件（其中 SVC/PendSV/SysTick 三个空函数早已 `#if 0` 注释，交给 FreeRTOS 的 `port.c`）；本文件不参与编译 | 保持原样 |
| `stm32f10x_conf.h` | 保留原文件（包含全部标准库头文件），未改 | 保持原样 |
| `bsp_lcd.c/.h` | FSMC + ILI9341 驱动：`ILI9341_SetWindow()`、填色、画框、画字；**MADCTL=0x88 的上下翻转在这里统一处理** | 新增（替换旧 lcd.c） |
| `bsp_font.c/.h` | 三套点阵字库：8×16（英文/数字/符号）、16×32（大写+数字）、24×40（只含 0-9 和冒号，做大号时钟） | 新增（替换旧 font816） |
| `bsp_tpad.c/.h` | 电容触摸按键 TPAD1（PA1 / TIM5_CH2 输入捕获）：5 次采样取中位数校准、门限判定、二次确认去抖、按住不连发 | 新增（替换旧 tpad.c） |
| `bsp_xpt2046.c/.h` | 电阻触摸 XPT2046 驱动：**只保留驱动文件**，主程序只调用一次 `XPT2046_Init()` 把引脚定住，**任何任务都不再轮询它** | 新增（替换旧同名文件） |
| `bsp_led.c/.h` | 七色灯 PB5 红 / PB0 绿 / PB1 蓝（低电平亮），查表输出 7 种颜色 | 新增 |
| `bsp_beep.c/.h` | 蜂鸣器 PA8，高电平响 | 新增 |
| `bsp_key.c/.h` | 机械按键 PA0 / PC13，上拉输入 + EXTI 上升沿；中断里只负责唤醒按键任务，消抖和长短按都在任务里做 | 新增 |
| `bsp_dht11.c/.h` | DHT11（PE6）单总线读取；TIM2 做 1 µs 计时；只在测每 bit 高电平宽度时短暂关中断（≤120 µs） | 新增（替换旧 dht11.c） |
| `bsp_usart.c/.h` | USART1（PA9/PA10，115200 8N1），接收中断把字符塞进队列；`USART_Printf()` 带互斥锁，防止多个任务打印串行 | 新增 |
| `bsp_rtc.c/.h` | 内部 RTC：LSE 起振失败自动退 LSI；`BKP_DR1=0x5A5A` 标记；首次上电用编译时刻（北京时间）减 8 小时存 UTC；读出时 +8 小时显示北京时间 | 新增（替换旧 rtc.c） |
| `app_ctrl.c/.h` | 全局状态 `g_sys` + 5 个控制任务：LED、蜂鸣器 SOS、按键、串口命令、DHT11 | 新增 |
| `app_ui.c/.h` | 3 个页面绘制 + UI 任务（20 ms 轮询 TPAD，100 ms 刷新动态区域） | 新增 |

底层库：`C:\abcde\Demo_Code\Libraries\` 保留你原来的标准外设库和 CMSIS（`core_cm3.c` 照旧参与编译）；`FreeRTOS\` 是 V11.3.1 的 `tasks.c / queue.c / list.c` + `portable/RVDS/ARM_CM3`（Keil AC5 用）+ `portable/MemMang/heap_4.c`。

**Keil 工程文件改了这些（只加文件，不改架构）**
1. `USER` 组：13 个文件（main.c、app_ctrl.c、app_ui.c、bsp_beep/dht11/font/key/lcd/led/rtc/tpad/usart/xpt2046.c）。
2. `FWLB` 组新增：`stm32f10x_fsmc.c`、`stm32f10x_exti.c`、`stm32f10x_pwr.c`、`stm32f10x_bkp.c`、`stm32f10x_rtc.c`。
3. 头文件包含路径清理成实际存在的 5 条；C 语言选项勾上 C99（`<uC99>1</uC99>`）。
4. 器件、输出名、输出目录保持原样：`Output\Hex_ZH.hex`。

---

## 三、引脚占用核对与冲突检查

| 功能 | 引脚 | 说明 |
|---|---|---|
| LCD FSMC | PD0/1/4/5/7/8/9/10/11/14/15，PE7~PE15 | PD7=NE1（片选，对应 0x60000000），PD11=A16（RS，对应 0x60020000） |
| 背光 | PD12 | 低电平点亮 |
| XPT2046 | PD13 CS、PE0 CLK、PE2 DIN、PE3 DOUT、PE4 PENIRQ | 仅初始化，不轮询 |
| TPAD1 | PA1（TIM5_CH2 输入捕获） | R20 外部上拉到 3V3 |
| 七色灯 | PB5 红 / PB0 绿 / PB1 蓝 | 低电平亮 |
| 蜂鸣器 | PA8 | 高电平响 |
| KEY1 / KEY2 | PA0 / PC13 | 高电平有效，EXTI0 / EXTI13 上升沿 |
| USART1 | PA9 TX / PA10 RX | 115200 8N1 |
| DHT11 | PE6 | 单总线 |

**冲突检查结果：没有引脚打架。** 几个容易踩的点已处理：

1. **PC13 和 RTC 冲突**：PC13 复位后还兼职 RTC 侵入检测/校准时钟输出。`RTC_Init()` 里先开备份域时钟并执行 `BKP_TamperPinCmd(DISABLE)`，`KEY_Init()` 最后才把 PC13 配成下拉输入，所以 KEY2 能正常用。
2. **PE0/PE2/PE3/PE4 和 FSMC**：它们虽是 FSMC 的 NBL/A19/A20 复用脚，但 LCD 是 16 位 SRAM 异步模式，不用 NBL，当普通 GPIO 给 XPT2046 没问题。
3. **PB3/PB4（JTAG）没动**，PA13/PA14 保留 SWD 下载调试。
4. **PA0 是 WKUP 脚**：当普通 EXTI0 按键用没问题。
5. 定时器分配：TIM2 给 DHT11 做微秒计时，TIM5 给 TPAD，SysTick 归 FreeRTOS，互不打扰。

---

## 四、五个必须保留的功能 + RTC + 三页面（大白话版）

### 1. 串口命令（`bsp_usart.c` + `app_ctrl.c` 的 `vTaskCmd`）

- 串口中断**只干一件事**：收到一个字节就丢进 FreeRTOS 队列，马上退出中断。
- `vTaskCmd` 任务阻塞等队列，拿到字符后按表干活：

  | 字符 | 动作 |
  |---|---|
  | `1` | 七色灯打开并开始循环（如果原来是关的，从红色开始）；`last_cmd='1'` |
  | `2` | 七色灯关 |
  | `3` | 蜂鸣器 SOS 打开 |
  | `4` | 蜂鸣器关（蜂鸣器任务每 10 ms 检查一次开关，最多 10 ms 就停） |
  | `0` | 灯关 + 蜂鸣器关（全部关闭） |
  | 其他 | 忽略，但串口回一句提示；`\r` `\n` 直接忽略 |

- 每个命令都会通过 `USART_Printf` 回显确认，最近一次**有效**命令存在 `g_sys.last_cmd`，显示在第 2 页。

### 2. 机械按键（`bsp_key.c` + `app_ctrl.c` 的 `vTaskKey`）

- 中断（`EXTI0_IRQHandler` / `EXTI15_10_IRQHandler`）只清中断标志并唤醒按键任务，**不做任何判断**。
- 按键任务每 10 ms 采样一次，用状态机做三件事：
  - **消抖**：连续 2 次（20 ms）读到相同电平才算数；
  - **长按**：按下满 1000 ms 还按着 → 置 `long_fired=1`，执行长按动作；
  - **短按**：只在**松手**那一刻、并且 `long_fired==0` 才执行短按动作。
- 这样 **KEY1 长按 1 秒只切背光，松手时不会再触发 SOS**，从逻辑上保证两者不可能同时响应。
- KEY1 短按 = SOS 开关；KEY1 长按 = 背光开关；KEY2 短按 = 七色灯开关（KEY2 长按无动作，也不会误触发短按）。
- 背光灭时 TPAD 不翻页，这点在 UI 任务里判断。

### 3. 七色灯（`bsp_led.c` + `vTaskLed`）

- 颜色表：红(1,0,0) 黄(1,1,0) 绿(0,1,0) 青(0,1,1) 蓝(0,0,1) 紫(1,0,1) 白(1,1,1)，1 表示对应引脚输出低电平点亮。
- LED 任务每 20 ms 醒一次，亮灯状态下数 25 次（=500 ms）就换下一个颜色；20 ms 的节拍让“关灯命令”也能在 20 ms 内生效，而不是等 500 ms。

### 4. 蜂鸣器 SOS（`vTaskBeep`）

- 用一张毫秒表做状态机：`150,150, 150,150, 150,450`（S）`450,150, 450,150, 450,450`（O）`150,150, 150,150, 150,1500`（S + 停顿），每对是「响多久、停多久」。
- 延时切成 10 ms 小段，每段都看一眼 `g_sys.beep_on`，关掉后 10 ms 内静音，不会卡在一个 1.5 s 的长延时里。

### 5. DHT11（`bsp_dht11.c` + `vTaskDht`）

- 上电等 300 ms 后开始读，之后用 `vTaskDelayUntil` 严格每 1000 ms 读一次。
- 读时序：主机拉低 ≥18 ms → 释放 → 等 80 µs 低 + 80 µs 高响应 → 收 40 bit（每 bit 先 50 µs 低，再测高电平宽度：>50 µs 是 1，否则是 0）→ 校验和。
- 测每个 bit 高电平时只关中断 ≤120 µs（`taskENTER_CRITICAL`），读完立刻开，**不会因为 4 ms 全程关中断把 FreeRTOS 的 1 ms 节拍搞丢**。
- 结果写进 `g_sys`（温度整数/小数、湿度整数/小数、状态 OK/ERR），并串口打印：`[DHT11] T=25.3 C  H=48.0 %RH  status=OK`。
- 读失败时状态变 ERR，数值保留上一次成功的（从没成功过就显示 `--.- C` / `-- %RH`）。上电还没读到第一次时状态是 WAIT。

### 6. RTC（`bsp_rtc.c`）

- 供电：`PWR/BKP` 时钟 + `PWR_BackupAccessCmd(ENABLE)` 解锁备份域。
- 第一次上电（`BKP_DR1 != 0x5A5A`）：
  1. 开 LSE 并带超时等待起振；超时就关掉 LSE、改用 LSI，分频值分别 32767 / 39999；
  2. 写入默认时间：把 `__DATE__`、`__TIME__`（编译器打包时的电脑本地时间，即北京时间）换算成 1970 年起的秒数，**减 8 小时**得到 UTC 存进 RTC 计数器；
  3. `BKP_WriteBackupRegister(BKP_DR1, 0x5A5A)` 打标记。
- 以后每次上电（有 CR1220 电池）：标记还在 → 不再动计数器和分频，只重新同步一下，时间接着走。
- `RTC_GetDateTime()`：计数器 + 8 小时 = 北京时间，用公历算法拆出年月日时分秒，星期 = `(天数 + 4) % 7`（1970-01-01 是星期四）。
- 串口启动日志会打印当前用的是 `LSE 32.768kHz` 还是 `LSI fallback`。

### 7. 三页面 UI（`app_ui.c`）

**公共部分**

- 标题栏（y 0~29）：左 `STM32 MONITOR`，右 `PAGE 1/3` / `PAGE 2/3` / `PAGE 3/3`，底部有分隔线和小段青色点缀。
- 底部按钮框（y 286~313）：第 1、2 页写 `TPAD: NEXT PAGE`，第 3 页写 `TPAD: BACK TO PAGE 1`。

**PAGE 1 时间 + 环境**

- 大号时钟 `HH:MM:SS`（24×40 字库，y 36~75）；
- 日期 + 星期 `2026-12-21 MON`（y 84）；
- `TEMP` 标签 + `25.3 C` 大数字（16×32，y 112~143）；`HUMI` 标签 + `48 %RH` 大数字（y 152~183）；
- 状态大字 `WAIT`（黄）/ `OK`（绿）/ `ERR`（红）+ 两行说明，例如 `DHT11 READ OK` / `SAMPLED EVERY 1000MS`、`DHT11 NO RESPONSE` / `CHECK PE6 / MODULE`。

**PAGE 2 系统状态 + 板卡信息**

- `LED: ON` / `LED: OFF` + 7 个 24×24 色块（R Y G C B P W）：亮灯时显示真彩色、**当前颜色套白色 2 px 高亮框**；关灯时 7 个色块全部变灰、无高亮；
- `BEEP: SOS PLAYING` / `BEEP: IDLE`；
- `CMD : 1`（最近一次串口命令，没有则 `CMD : NONE`）；
- `KEY : K1 SHORT` / `K1 LONG 1S` / `K2 SHORT` / `TPAD TAP` / `NONE`；
- 板卡信息四行：`MCU: STM32F103VET6`、`LCD: ILI9341 240x320`、`TOUCH: XPT2046`、`RTOS: FreeRTOS V11`。

**PAGE 3 操作指南（纯静态）**

- `UART CMD  115200 8N1` 标题条 + 5 行命令表（1/2/3/4/0），命令字符用琥珀色、说明用白色；
- `KEYS & TPAD` 标题条 + 4 行按键说明（`K1 SHORT : SOS ON/OFF`、`K1 LONG1S: LCD BACKLIGHT`、`K2 SHORT : LED 7-COLOR`、`TPAD TAP : SWITCH PAGE`）。

三页内容各管各的，**不重复**：时间和温湿度只在第 1 页，系统状态/板卡信息只在第 2 页，说明只在第 3 页。

### 8. 翻页规则（重点，全在 `vTaskUi` 里）

- UI 任务每 **20 ms** 醒一次：
  1. 先看背光状态有没有变；背光从灭变亮 → 标记“整页重画”（因为灭灯期间屏上内容可能已经旧了）。
  2. 调 `TPAD_Scan()`：确认到一次“按下”事件才返回 1（一次按下只返回一次，按住不连发）。**只有返回 1 且背光亮着**才 `s_page = (s_page + 1) % 3` 并标记整页重画。没有定时器、没有自动翻页、也没有任何 XPT2046 轮询——你不按就永远停在当前页。
  3. 需要整页重画就 `ui_draw_full()`：清屏 → 标题栏 → 当前页静态内容 → 底部框 → **把记录“上次画了什么”的影子变量全部清零** → 立刻画一遍动态数值。
  4. 否则背光亮的条件下每 5 个 20 ms（=100 ms）调一次 `ui_refresh_dynamic()`：**每个字段和影子变量比对，只有值变了才擦掉那一小块重画**。例如时钟每秒只重画一次时钟区域，温湿度 1 秒才变一次，所以平时几乎不刷屏，不闪。
- 背光灭时：不翻页、不刷新、LCD 总线完全不动；再点亮时整页重画一次。

### 9. TPAD 怎么做到“稳”的（`bsp_tpad.c`）

- 每次采样：PA1 先当推挽输出拉低把电容放干净 → 计数器清零 → PA1 切成浮空输入（此时连着 TIM5_CH2，外部 R20 开始给电容充电，电压上升）→ 等上升沿捕获，CCR2 里的数就是“充电花了多少个 0.667 µs”。手一碰，电容变大，充电变慢，数值变大。
- 一次判断取 5 个样本，丢掉超时/异常的，剩下排序取中间那个（中位数），个别毛刺影响不了结果。
- 上电校准也取 5 个样本的中位数当基准；结果不在 60~600 之间（比如上电时手正按着）就退回 218。
- 判定带“回差”：样本 > 基准+100 认为按下，样本 < 基准+50 认为松开，中间地带不动，防止临界抖动。
- 状态机要求连续 2 次扫描（约 40 ms）都超过/低于门限才改状态；并且只在“未按下→已按下”那一瞬间上报一次事件，所以按住不连发。
- 松手且数值离基准很近时，基准会做非常慢的跟踪（`(基准*15+样本+8)/16`），用来跟温漂；手按着的时候不会去拉基准。
- 每次 `TPAD_Scan` 耗时约 0.5~1.5 ms，放在 20 ms 的 UI 循环里很轻松。

### 10. 屏幕方向：为什么 MADCTL=0x88 还要在 `ILI9341_SetWindow()` 里翻 Y

- MADCTL 写 `0x88` = MY(上下翻转) + BGR，这是要求的配置（不能用 0xC8，否则左右也反了，文字会镜像）。
- 因为 MY=1 时屏内部的行地址 0 在玻璃最下面，为了让我们画图时仍然保持“y=0 是最上面”的直觉坐标，`ILI9341_SetWindow()` 里把 Y 范围换算成 `面板页地址 = 319 - y`；
- 同时 `LCD_DrawChar()` 写一个字模时**从最后一行（底部）往第一行（顶部）写**，正好抵消这次翻转，最终屏幕上是正的、不镜像的。上面的界面只关心 0~239 / 0~319 的普通坐标即可。
- FSMC 配置按规格：Bank1 NOR/SRAM1、16 位、SRAM 类型、模式 B、扩展模式关闭、ADDSET=1、DATAST=4。

---

## 五、代码质量自查

**1）任务栈与堆（`app_ctrl.h` / `FreeRTOSConfig.h`）**

| 任务 | 优先级 | 栈（字，1 字=4 字节） | 说明 |
|---|---|---|---|
| LED | 1 | 128 | 只用几个局部变量 |
| BEEP | 2 | 128 | 同理 |
| DHT | 2 | 320 | 调 `USART_Printf`（内部 128 字节缓冲 + vsnprintf） |
| KEY | 3 | 320 | 调 `USART_Printf` |
| CMD | 3 | 320 | 调 `USART_Printf` |
| UI | 3 | 448 | 画图嵌套调用 + `USART_Printf` + `TPAD_Scan` |
| IDLE | 0 | 128 | `configMINIMAL_STACK_SIZE` |

合计约 1.8 K 字 ≈ 7 KB，加上 TCB/队列/互斥量约 1 KB，**堆开 12 KB**，还剩约 3~4 KB 余量；芯片有 64 KB SRAM。Keil 链接结果 RAM 共 13.5 KB。

**2）中断优先级（`NVIC_PriorityGroup_4`，4 位抢占优先级）**

- `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5`：会调用 `FromISR` API 的中断，数字优先级必须 ≥5。
- USART1、EXTI0、EXTI15_10 都设成 **6**，合法；FreeRTOS 的 SysTick/PendSV 设成最低 15。
- EXTI 的 NVIC 通道在按键任务第一次运行时才打开（`KEY_EnableIrq()`），避免调度器还没启动就进中断调 `xTaskNotifyFromISR`。

**3）竞争条件**

- 任务之间共享的只有 `g_sys` 里的 `uint8_t`/`char` 字段，Cortex-M3 上单字节读写是原子的，不会读到“半个数”。
- 多个任务要打印时用 `USART_Printf` 里的互斥量串行化（调度器未启动时自动跳过加锁，避免启动日志出问题）。
- 多字段关联数据（例如温湿度和状态）都是同一个任务按“先写数值、最后写状态”的顺序更新，UI 看到的要么是旧完整状态，要么是新完整状态。
- 串口中断 → 队列 → 命令任务，中断里不碰业务变量。

**4）数组越界**

- 所有字符串缓冲都按最长内容留了余量（时间 9、日期 15、温湿度 7、命令 14、打印 128），并手工写 `'\0'`。
- `tpad_median()` 的 `buf[5]` 用 `n` 计数，只有有效样本才写入，`n` 最大 5。
- DHT11 的 `buf[5]` 下标 `i>>3`（i=0~39 → 0~4）。
- 字库取字时有字符集判断，找不到的字符画空格，不会越界读字库；`sos_pattern` 用 `sizeof` 算长度，步进每次 +2 并回绕。
- FreeRTOS 堆 12 KB，创建任务失败时有串口报错兜底。

**5）显示坐标**

- `LCD_FillRect` 自动裁剪到 240×320；`LCD_DrawChar` 只要有一个像素会超出屏幕就整字不画；`LCD_DrawString` 到右边缘自动停。
- 三页里每个字符串的宽度都算过（最大 22 个字符 ×8=176 px，起点 x=16 → 192 < 240；`TPAD: BACK TO PAGE 1` 21×8=168 居中），全部在屏内；用相同坐标模拟渲染的预览图见 `Docs/ui_preview.png`。

---

## 六、编译与验证（实际结果）

- 工程：`C:\abcde\Demo_Code\Project\RVMDK（uv4）\iSO-STM32.uvprojx`，Target 名「代码模板」，器件 STM32F103ZE（与 VE 同为 512K Flash / 64K RAM，沿用原件未改），编译器 **ARM Compiler V5.05 update 2（AC5）**，输出 `Output\Hex_ZH.hex`。
- **Keil 实测构建结果（2026-12-21 19:21）**：

  ```
  "..\..\Output\Hex_ZH.axf" - 0 Error(s), 0 Warning(s).
  Program Size: Code=24676 RO-data=6476 RW-data=180 ZI-data=13548
  FromELF: creating hex file...
  ```

  即 Flash 约 31.3 KB（Code+RO+RW），RAM 约 13.7 KB（含 12 KB FreeRTOS 堆）。生成的 `Output\Hex_ZH.hex` 为 88 KB（Intel HEX 文本），可直接用 FlyMcu 下载。
- 另外用同一套源文件（30 个 C 文件 + 启动文件）在命令行完整编译链接复核了一遍：0 Error、0 Warning、链接通过。
- 这份工程使用的是 FreeRTOS 的 `portable/RVDS/ARM_CM3` 端口，与 AC5 配套——不要把它改成 GCC 端口，否则 AC5 编不过。

---

## 七、上板时如果现象不对，先看这里

1. **整屏上下颠倒或左右镜像**：说明这块屏玻璃的扫描方向和通用 ILI9341 不同。只需改 `bsp_lcd.c` 里 `ILI9341_SetWindow()` 的 Y 换算（或 `LCD_DrawChar` 的行循环方向），不用动 UI 代码。
2. **串口打印 `RTC clock: LSI fallback`**：LSE 没起振。检查 CR1220 电池、32.768 kHz 晶振（PC14/PC15）；LSI 也能走时，只是精度差。
3. **时间每次断电都回到编译时刻**：没有装 CR1220 电池，`BKP_DR1` 标记保不住，属于正常现象；装上电池后第一次上电会写入编译时刻，之后靠电池保持。
4. **TPAD 没反应或太灵敏**：看串口启动日志 `[INIT] TPAD baseline: xxx`。上电校准那一下手不要碰触摸按键；门限在 `bsp_tpad.c` 顶部 `TPAD_PRESS_DELTA / TPAD_RELEASE_DELTA` 可调。
5. **DHT11 一直 ERR**：确认是 3.3 V 供电的 DHT11 模块、数据脚接 PE6；上电后第一次读数在 300 ms 左右，之后每 1000 ms 一次。
6. **Keil 里看不到新文件**：当前打开的窗口是工程更新前启动的，关闭工程重新打开 `iSO-STM32.uvprojx` 即可（不要保存旧文件缓冲区）。
