# PCM 格式契约

[English ↓](#pcm-format-contract)

权威定义：`src/core/pcm.hpp`。

| 项目 | 值 |
| --- | --- |
| 采样率 | 48,000 帧/秒 |
| 样本 | Float32，4 字节|
| 声道 | 双声道，交错排列：L0、R0、L1、R1… |
| 每帧 | 2 个样本，8 字节 |

# PCM Format Contract

[中文 ↑](#pcm-格式契约)

Source of truth: `src/core/pcm.hpp`.

| Item | Value |
| --- | --- |
| Sample rate | 48,000 frames/s |
| Sample | Float32, 4 bytes |
| Channels | Stereo, interleaved: L0, R0, L1, R1… |
| Frame size | 2 samples, 8 bytes |
