# 第三方组件

本源码仓库收录轻剪源文件、原创图标和构建脚本。构建便携包时，脚本从开发者提供的依赖目录复制以下组件。

| 组件 | 用途与边界 | 已验证版本和来源 |
| --- | --- | --- |
| libVLC、libvlccore、VLC 插件 | 动态加载本地媒体预览引擎 | VLC 3.0.21 Windows x64，含 SDK 的 [VideoLAN 官方发行目录](https://download.videolan.org/pub/videolan/vlc/3.0.21/win64/) |
| FFmpeg、FFprobe | 独立进程，分别用于编码和媒体探测 | 已验证 FFmpeg N-124406-gb5c7c7d273，Windows x64 GPL 构建。可获取带 libx264 的 [BtbN Windows 构建](https://github.com/BtbN/FFmpeg-Builds) |
| MinGW-w64 / GCC | 构建时使用 g++ 和 windres，应用使用静态 GCC 运行库 | 已验证 MSYS2 MinGW64 GCC 16.2.0。[MSYS2](https://www.msys2.org/) |

验证过的 VLC 文件名为 `vlc-3.0.21-win64.7z`，SHA-256 为 `9d2b24d6bc4196b3da8d181a3878678ba272e2a7690321f8826da76a69b2fb9c`。[上游校验文件](https://download.videolan.org/pub/videolan/vlc/3.0.21/win64/vlc-3.0.21-win64.7z.sha256)

## 发布二进制时

构建脚本将 VLC 发行包的 COPYING、AUTHORS 及所用 FFmpeg 发行包的 LICENSE 复制到便携目录的 `licenses/`。这些文件来自实际输入包。不同 VLC 插件及其依赖可能采用不同许可。FFmpeg 的许可取决于启用的组件，本项目已测试的发行包包含 GPLv3 许可文本。

维护者发布带依赖的二进制时，请记录实际构建版本、配置及来源，保留适用的许可和署名，并按相应条款提供与所分发二进制匹配的对应源码和构建材料。上游项目首页用于追溯项目，具体构建请关联实际版本。[FFmpeg 许可说明](https://ffmpeg.org/legal.html) · [VLC 3.0.21 源码](https://download.videolan.org/pub/videolan/vlc/3.0.21/)
