# MIDI3DWorld

Milestone 1.2 通过 miniaudio `ma_device` 将实时生成的 PCM 送到系统默认输出设备。Demo 提供 440 Hz 正弦音、低音量伪随机噪声和无声设备检查。

## 第一阶段程序骨架

第一阶段的长期结构由 PCM Core、`PcmRenderer` 和 `PlaybackDevice` 建立。`SignalGenerator` 只是可替换的测试生产者；正式运行时，Application Layer 负责创建生产者、把 renderer 注入消费者，并管理播放生命周期。

```mermaid
flowchart LR
    A[Application Layer<br/>main / DemoApplication] -->|创建并持有| P[PCM Producer<br/>当前为 SignalGenerator]
    A -->|注入 PcmRenderer| D[PlaybackDevice]
    P -->|按请求写入 StereoPcmOutput| C[PCM Core<br/>48 kHz Float32 Stereo]
    C -->|稳定格式与回调契约| D
    D -->|封装第三方设备 API| M[miniaudio]
    M -->|选择平台后端| O[WASAPI / Linux Audio Backend]
    O --> H[系统音频栈与输出设备]
```

PCM Core 定义格式、帧缓冲布局、Frame Cursor 和 `PcmRenderer`。renderer 借用 producer 对象，仅通过函数指针和 `userData` 连接数据生产与播放；producer 必须比 `PlaybackDevice` 活得更久。将来替换测试信号时，Application Layer 可以改为组装 MIDI/音频 Pipeline，PCM Core 与设备消费者继续保持独立。

## 目录与命名空间约定

- `src/core`（`midi3d::audio`）：跨生产者与设备共享的 PCM 数据契约。采样率、声道数及 Float32 约束统一定义在 `src/core/pcm.hpp`。
- `src/output`（`midi3d::output`）：设备生命周期及 miniaudio 适配；第三方库类型不进入 Core。
- `tests`：长期维护的契约和集成检查，修改 Core 或设备边界时应一并 review。
- `demos`（`midi3d::demo`）：可替换的应用示例和测试信号源。它不是正式产品逻辑的唯一归属，但仍应 review 其对公共接口的使用。

命名空间按子系统职责命名，不要求每一级目录都映射成一级 namespace。当前 `midi3d::audio`、`midi3d::output`、`midi3d::demo` 足够；新增稳定子系统时再增加对应命名空间。

## 构建与测试

格式参数见 [PCM 格式契约](docs/pcm-format.md)；语言、工具链与依赖版本见 [构建与语言版本](docs/build-toolchain.md)。

需要 CMake 3.20 或更新版本、C 和 C++20 编译器，以及对应生成器的构建工具。Windows 可使用 Visual Studio 2022 C++ 工具链及 Windows SDK。Linux 可使用 GCC 12 或更新版本、Make 及系统 C 库开发文件。实际播放需要系统有可用的音频后端和默认设备，Linux 的 miniaudio 会按系统环境在运行时加载音频后端。

首次配置需通过 HTTPS 访问 `codeload.github.com`。CMake 使用 [miniaudio 0.11.26](https://github.com/mackron/miniaudio/releases/tag/0.11.26) 的官方 `miniaudio` Target，固定提交 `877ea4a7c2601c7b0f2a44e83dfac42e6470fea6` 与源码归档 SHA-256，源码缓存在构建目录的 `_deps` 中。仅验证生成器时，配置加 `-DMIDI3D_BUILD_PLAYBACK=OFF` 即可离线构建。

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release -V
```

使用单配置生成器时，若需要 Release 优化，在配置命令末尾加 `-DCMAKE_BUILD_TYPE=Release`。

CTest 无声运行，检查波形、声道、分块连续性，以及 Null Backend 下的设备回调和启停。Null Backend 结果只能说明软件路径运行成功。

## 耳机试听

在系统声音设置里选择耳机作为默认输出，并先调低系统音量。顺序播放仅左耳的正弦音、仅右耳的正弦音、双耳的轻微噪声。Windows 使用 Visual Studio 生成器时，命令如下。

```powershell
.\build\Release\pcm_playback.exe --channel left --seconds 2
.\build\Release\pcm_playback.exe --channel right --seconds 2
.\build\Release\pcm_playback.exe --signal noise --seconds 3
```

Linux 默认构建目录下的可执行文件为 `./build/pcm_playback`。`--signal silence` 用全零 PCM 检查真实设备的启停。`Ctrl+C` 也会走正常淡出。程序启动时会打印实际打开的设备和后端。

## PCM 数据流

miniaudio 回调提供可写缓冲区和本次请求的 Frame 数。`SignalGenerator::render` 直接写入 48 kHz 的 `L0, R0, L1, R1, ...` 并推进 64 位 Frame Cursor。正弦信号按绝对帧位置计算相位，随机信号每帧推进一次固定种子的随机数引擎。分块长度变化时两种信号都保留连续时间轴。替换上游时，调用方只需提供新的 `PcmRenderer`。

缓冲区由 miniaudio 提供，生成器只在回调期间借用。启动和停止时用 miniaudio Fader 在原缓冲区做 50 ms 的增益渐变，淡出后再渲染 200 ms 静音。控制线程持有设备和生成器，负责初始化、停止、销毁及打印。音频线程独占生成器的采样状态。两条线程通过无锁原子标志交换停止请求和完成状态，PCM 生成速度由设备请求驱动。

历史验证资料集中在 [`reference/`](reference/README.md)。
