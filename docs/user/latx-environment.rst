LATX 配置参考
=============

LATX 的默认配置适合先验证程序能否运行。只有在准备 guest 运行时、排查兼容性
问题或收集调试信息时，才建议修改配置；每次只改一个选项，便于判断实际影响。

配置在 guest 启动时读取。运行中的 guest 不会因为配置文件或环境变量变化而
热切换行为。


快速用法
========

仅为一次运行设置选项：

.. code-block:: bash

    LATX_SOFTFPU=1 latx-x86_64 /path/to/x86_64-program

使用命令行参数得到相同效果：

.. code-block:: bash

    latx-x86_64 -latx-softfpu 1 /path/to/x86_64-program

为某个 guest 持久设置选项，可以把配置写入用户配置文件：

.. code-block:: ini

    [guest_program]
    LATX_SOFTFPU = 1

节名使用 guest 可执行文件的 basename，区分大小写。例如
``/opt/example/guest_program`` 对应 ``[guest_program]``。


配置优先级
==========

同一个选项出现在多个位置时，从高到低依次为：

1. 命令行参数。
2. 环境变量。
3. 用户配置文件 ``~/.config/latx-*.conf``。
4. 系统配置文件 ``/etc/latx-*.conf``。
5. 程序内置默认值。

高优先级设置会覆盖低优先级设置。为了避免难以追踪的组合，普通用户优先使用
一次性环境变量，确认有效后再写入配置文件。


配置文件
========

LATX 根据 guest 位数读取不同文件：

.. list-table::
   :header-rows: 1

   * - Guest
     - 系统配置
     - 用户配置
   * - i386
     - ``/etc/latx-i386.conf``
     - ``~/.config/latx-i386.conf``
   * - x86_64
     - ``/etc/latx-x86_64.conf``
     - ``~/.config/latx-x86_64.conf``

配置文件模板位于代码库的 ``configs/`` 目录。可以从模板创建用户配置：

.. code-block:: bash

    mkdir -p ~/.config
    cp configs/latx-x86_64.conf ~/.config/

文件中第一个 section 之前的键对所有 guest 生效，section 内的键仅对对应程序
生效：

.. code-block:: ini

    # 全局设置必须放在第一个 section 之前
    LATX_AOT = 0

    [guest_program]
    LATX_SOFTFPU = 1

    [another-program]
    LATX_ANONYM = 1

Meson 安装目标会把模板安装到 configure 指定的 ``sysconfdir``。默认值是
``/usr/local/etc``，但 LATX 运行时读取 ``/etc/latx-*.conf``；需要系统配置
直接生效时，请使用 ``--sysconfdir=/etc`` 配置构建。

``build-release.sh`` 生成的 ``tar.xz`` 包不包含配置模板，因此安装发布包不会
覆盖现有的 LATX 配置文件。


常用选项
========

下表以当前 O1 release 构建的默认行为为准。只有编译进翻译器的功能才接受对应
选项；配置文件包含不支持的选项时，LATX 会报告 ``no option``。

.. list-table::
   :header-rows: 1
   :widths: 22 12 66

   * - 选项
     - 默认值
     - 用途与注意事项
   * - ``LATX_AOT``
     - ``1``
     - 控制 AOT 预翻译。设为 ``0`` 可在排查缓存或翻译差异时关闭 AOT。软浮点、
       隐藏虚拟化和部分调试模式会自动关闭 AOT。
   * - ``LATX_KZT``
     - ``0``
     - 控制 64 位构建中的库直通。``1`` 表示按兼容性检查启用，``2`` 是供测试
       使用的强制模式。32 位构建不提供该选项。
   * - ``LATX_KZT_LIBS``
     - ``stable``
     - 可选的 KZT 库族选择。``-x11`` 从稳定集合关闭 X11，``x11`` 表示只启用
       X11 及其依赖，``+name`` 用于在稳定集合上增加已知的实验库族。
   * - ``LATX_KZT_LOG``
     - ``0``
     - 控制 KZT 关键降级日志。设为 ``1`` 时，release 构建也会在某个装载对象
       无法安全完成直通绑定时向标准错误输出原因，并记录最终库族集合和每个库
       是否启用 KZT wrapper 的决策；默认不输出，也不会改变安全降级行为。
   * - ``LATX_SOFTFPU``
     - ``0``
     - 浮点结果异常时可尝试 ``1``；``2`` 是另一种软浮点模式。非零值会自动
       关闭 AOT 和 rounding 优化，通常会降低性能。
   * - ``LATX_ANONYM``
     - ``0``
     - 设为 ``1``，对会检测虚拟化环境的 guest 隐藏部分 LATX 特征。启用时会
       自动关闭 AOT。
   * - ``LATX_SMC``
     - ``0``
     - 选择自修改代码处理策略。``0`` 按页失效，``1`` 按 TB 失效，``2`` 额外
       启用共享内存监控，``6`` 再启用 store helper。它不是简单的开关。
   * - ``LATX_AVX_CPUID``
     - ``1``
     - 仅 AVX 构建可用。设为 ``0`` 会改变 AVX 相关 CPUID 上报，但不会关闭
       已编译的 AVX 翻译；必须在 guest 启动前设置。
   * - ``LAT_LD_PREFIX``
     - ABI 路径
     - 覆盖动态链接 guest 的运行时根目录，等价于 ``-L <path>``。先用
       ``-runtime-info`` 确认当前选择，避免掩盖运行时安装问题。


实验性间接跳转 HASH
==================

``LATX_HASH=1`` 或 ``-latx-hash 1`` 在间接跳转中启用实验性 ``hash``
模式 1 指令，默认 ``0``。配置文件也接受 ``LATX_HASH``；仅接受 ``0``
和 ``1``，命令行优先于环境变量和配置文件。此选项不进行硬件能力检测，
只能在支持该指令的硬件或相应 QEMU 模型中开启。

指令编码为 ``0x00360000 | (imm << 10) | (rj << 5) | rd``。
模式 1 计算 ``((pc ^ (pc >> 16)) & 0xffff) << 4``，与原有 16 位
软件索引乘以 16 的结果相同。快速缓存直接使用这个字节偏移；普通缓存
将结果右移 1 位，对应 8 字节表项。软件索引、缓存大小和冲突处理保持不变。
模式 0 计算 ``{pc[23:18] ^ pc[17:12], pc[11:6] ^ pc[5:0], 3'b0}``，
当前间接跳转不使用此模式。

当前此开关只选择 HASH，不启用原子访问或 LSX 自动清高位，也不改变下文
已有浮点选项的选择规则。HASH 开关不改变 AOT 配置，可以与 AOT 同时启用；
AOT 仍由原有选项控制。这不是性能验证结果。

实验性 LSX 自动清高位
====================

``LATX_LSX_AUTO_CLEAR=1`` 或 ``-latx-lsx-auto-clear 1`` 声明目标硬件在普通
LSX 指令写入 128 位结果时，会同时清零对应 YMM 的高 128 位。默认 ``0``，
仅接受 ``0`` 和 ``1``，配置文件也接受此键。该选项不自动检测硬件，
只应在明确支持此行为的目标上开启。

开启后，各 AVX 翻译函数根据实际的写回路径判断：若目标 YMM 的高 128 位已清零，
则取消待清零标记，不再发清零指令。可使用 LSX 完成的逐元素整数运算、移位、广播
等 XMM 结果写回会选择 LSX；完整 YMM 运算保持 LASX。没有实际写回的同寄存器搬运、``VZEROUPPER``
等路径仍按需清零。开关开启时，每个待清零寄存器发一条 ``vori.b``，原样写回低
128 位并由硬件清高位；关闭时继续用 LASX 显式清零。已自行清零的 6600 标量指令
不受此开关影响。
普通 SSE 指令要求保留 YMM 高位，继续使用原有的保留逻辑。XMM 内部高 64 位清零
和内存中的 YMM 高半部副本也不受此开关影响。切换会改变翻译结果的开关时，须为
各设置使用独立的 AOT 缓存；仅修改开关不会使旧缓存失效。

此选项与 ``LATX_HASH``、``LATX_128CAL`` 和 AOT 开关独立，不改变软浮点配置，
也不强制关闭 AOT。使用 AVX 翻译路径时需构建 ``--enable-latx-avx-opt``。
例如在支持该行为的硬件上运行，并保持软浮点及其快速路径关闭：

.. code-block:: bash

    LATX_SOFTFPU=0 LATX_SOFTFPU_FAST=0 LATX_LSX_AUTO_CLEAR=1 \
        latx-x86_64 /path/to/x86_64-program

减少生成的清零指令不代表完整程序已经加速，实际收益需在目标硬件和代表性程序
上验证。

实验性硬件浮点选项
==================

以下选项默认均为 ``0``。它们用于支持额外浮点指令的实验硬件，普通 LSX、
LASX 或 LBT 支持并不表示处理器支持这些指令。当前没有自动检测或软件降级，
不要在不支持对应指令的处理器上启用，否则可能收到非法指令信号。

``LATX_FLOAT80`` 配合 ``LATX_SOFTFPU=2`` 使用，将选定的 x87 操作映射到
硬件 80 位浮点指令。忽略 ``0x10000`` 和 ``0x20000`` 位后，非零值为快速算术路径选择
80 位计算；其他操作按位选择：
``0x10/0x20`` 为 32/64 位整数输出，``0x40/0x80`` 为 32/64 位整数输入，
``0x100/0x200`` 为单/双精度输出，``0x400/0x800`` 为单/双精度输入，
``0x1000/0x2000`` 为绝对值/变号，``0x8000`` 为常量、移动和交换。

``LATX_FLOAT80`` 的 ``0x10000`` 和 ``0x20000`` 位分别启用 6600 的
``x86addi.w`` 和 ``x86addi.d``，用于 32 位和 64 位立即数 ADD 的标志计算。
``0x30000`` 同时启用两条，``0xffff`` 不启用任何一条。这两位不影响 x87，也不要求开启软浮点。

``LATX_SOFTFPU_FAST`` 继续选择各指令的快速路径，现在接受 64 位位掩码。
原有低 24 位不变。新增位 24 到 33 依次选择 ``FCOM``、``FCOMI``、
``FCOMIP``、``FCOMP``、``FCOMPP``、``FUCOM``、``FUCOMI``、``FUCOMIP``、
``FUCOMP``、``FUCOMPP``，位 34/35/36 选择绝对值、变号和条件移动。
新增比较指令路径还要求设置 ``LATX_FLOAT80`` 的 x87 位，因此原有的 ``FAST=-1``
不会单独启用新硬件指令。

``LATX_STACK=1`` 使用硬件 x87 栈寄存器，要求 ``LATX_SOFTFPU=2`` 且
``LATX_FLOAT80`` 设置了 x87 位。辅助函数调用前后会保存和恢复完整 80 位状态。
这不是设置 guest 内存栈大小的 ``LAT_STACK_SIZE``。

``LATX_128CAL`` 为 SSE 标量指令选择保留高位的专用硬件指令，各位为：
``0x1`` ADDsd、``0x2`` ADDss、``0x4`` SUBsd、``0x8`` SUBss、
``0x10`` MULsd、``0x20`` MULss。``0x3f`` 选择全部六条；如果上游寄存器
分析已经允许使用普通标量指令，则仍保留该路径。

对应命令行参数为 ``-latx-float80``、``-latx-stack``、``-latx-128cal`` 和
``-latx-softfpu-fast``，参数值与环境变量相同。


KZT 库族控制
============

``LATX_KZT`` 仍然是 KZT（库直通）总开关。这里的库族选择控制 guest 动态库
是否可以使用对应的 KZT wrapper，并不表示该库的所有函数都无条件调用 host
实现。为了保持 guest 可见状态，loader 协调、回调等自定义 wrapper 仍可能有意
回到 guest 翻译执行。

普通用户只需设置
``LATX_KZT=1``，此时启用当前版本的稳定库族。只有兼容性排查、二分和实验性
wrapper 测试需要设置 ``LATX_KZT_LIBS``。总开关为 ``0`` 时忽略库族选择。

库族名称、稳定状态和依赖关系由当前 LATX 构建定义，不在文档中维护一份容易
过期的静态清单。下面的 ``x11``、``gl`` 等名称只用于说明选择语法。

运行以下命令可以查询当前安装版本提供的清单，无需指定 guest 程序：

.. code-block:: bash

   latx-x86_64 --kzt-libs

``LATX_KZT_LIBS`` 只有两种写法，不能混用：

* 不带符号的名称表示“只启用这些库族”，例如 ``x11`` 或 ``x11,gl``；
* 全部带 ``+`` 或 ``-`` 时，以稳定集合为起点增加或关闭库族，例如
  ``-x11`` 或 ``+x11,-vulkan``。

未设置、空值和 ``stable`` 都表示稳定集合。``stable`` 必须单独使用。库族名
大小写不敏感，逗号两侧允许空白。这里不提供 ``all``：未来新增实验库族时，
旧配置不应在升级后自动启用尚未验证的 wrapper。

依赖由 LATX 自动处理。例如 ``LATX_KZT_LIBS=gl`` 实际启用
``core,x11,gl``；``LATX_KZT_LIBS=-x11`` 会保留 ``core``，并同时关闭依赖
X11 的 ``gl``、``vulkan`` 和 ``vaapi``。这样不会把 host 库创建的对象交给已经
回退 guest 翻译的依赖库。

以 ``libdl`` 为例，guest ``dlopen`` 会先进入 LAT 的自定义 wrapper。目标库有
安全 KZT wrapper 时，LAT 才装载对应的 host 库；目标库没有 wrapper 时，LAT
会重新进入 guest ``dlopen``，由 ``cpu_loop`` 翻译执行 guest loader。因而
``core`` 是 KZT 的基础 wrapper 和 loader 协调库族，不是“完整原生 libdl”开关。

未知库族、空项、混合两种写法，或者同时写 ``+x11`` 和 ``-x11`` 都属于配置
错误。LATX 会报告原因、关闭本次运行的全部 KZT，并继续完整翻译 guest 库，
不会忽略错误后继续走非预期的 native 路径。``LATX_KZT`` 只接受 ``0``、``1``、
``2``，``LATX_KZT_LOG`` 只接受 ``0``、``1``；其他值同样按配置错误处理。

常见用法：

.. code-block:: bash

    # 关闭全部 KZT
    LATX_KZT=0 latx-x86_64 /path/to/program

    # 启用当前稳定库族
    LATX_KZT=1 latx-x86_64 /path/to/program

    # 从稳定集合临时关闭 X11 及其依赖者
    LATX_KZT=1 LATX_KZT_LIBS=-x11 \
        latx-x86_64 /path/to/program

    # 只启用 X11 及其必要依赖，便于调试和二分
    LATX_KZT=1 LATX_KZT_LIBS=x11 LATX_KZT_LOG=1 \
        latx-x86_64 /path/to/program

所有选项都可以写入应用 section。例如只对 ``gtkperf`` 关闭 X11：

.. code-block:: ini

    [gtkperf]
    LATX_KZT = 1
    LATX_KZT_LIBS = -x11

高优先级配置会完整替换低优先级的 ``LATX_KZT_LIBS`` 字符串，不会跨配置来源
拼接集合，因此环境变量覆盖应用配置后的结果仍可直接复现。


指定 guest 运行时
==================

查看 64 位或 32 位翻译器当前选择的运行时：

.. code-block:: bash

    latx-x86_64 -runtime-info
    latx-i386 -runtime-info

输出中的 ``runtime_root`` 是动态链接器和 guest 库的查找根目录，
``runtime_source`` 说明该值来自内置默认、配置文件、环境变量还是命令行。

临时使用自定义运行时：

.. code-block:: bash

    LAT_LD_PREFIX=/path/to/x86_64-root \
        latx-x86_64 /path/to/x86_64-program

也可以使用命令行参数：

.. code-block:: bash

    latx-x86_64 -L /path/to/x86_64-root /path/to/x86_64-program

ABI 1.0 的默认目录是 ``/usr/gnemul/latx-i386`` 和
``/usr/gnemul/latx-x86_64``；ABI 2.0 的默认目录是
``/usr/gnemul/lat-i386`` 和 ``/usr/gnemul/lat-x86_64``。


调试选项
========

``latxbuild/build32-dbg.sh`` 和 ``latxbuild/build64-dbg.sh`` 生成的 debug
翻译器提供额外日志参数。常用入口包括：

.. list-table::
   :header-rows: 1

   * - 命令行
     - 环境变量
     - 用途
   * - ``-strace``
     - ``LAT_STRACE``
     - 记录 guest 系统调用。
   * - ``-strace-error``
     - ``LAT_STRACE_ERROR``
     - 仅记录失败的 guest 系统调用。
   * - ``-d <items>``
     - ``LAT_LOG``
     - 启用指定 QEMU/LATX 日志类别。
   * - ``-D <file>``
     - ``LAT_LOG_FILENAME``
     - 把日志写入文件，默认输出到 stderr。
   * - ``-g <port>``
     - ``LAT_GDB``
     - 启动后等待 guest GDB 远程连接。

低层优化和调试参数会随实现变化。完整注册表以
``linux-user/main.c`` 中的 ``arg_table`` 为准，默认值以
``target/i386/latx/latx-options.c`` 中的 ``options_init()`` 为准。问题定位流程
请参阅 `调试与问题定位指南`_。


.. _调试与问题定位指南: https://github.com/lat-opensource/lat/wiki/%E8%B0%83%E8%AF%95%E4%B8%8E%E9%97%AE%E9%A2%98%E5%AE%9A%E4%BD%8D%E6%8C%87%E5%8D%97
