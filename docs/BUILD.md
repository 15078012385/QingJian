# Windows x64 构建、验证和发布

从项目根目录打开 PowerShell。以下路径是示例；请把依赖解压到对应位置，或将参数换成自己的路径。

## 1. 准备工具链

使用 x64 MinGW-w64 的 `g++` 和 `windres`。已验证 MSYS2 的 MINGW64 环境。若安装于默认位置，可以仅为当前 PowerShell 会话设置路径。

```powershell
$env:Path = "C:\msys64\mingw64\bin;$env:Path"
g++ -dumpmachine
windres --version
```

目标架构应显示 `x86_64-w64-mingw32`。源码使用 C++20。

## 2. 准备媒体组件

- 解压 VLC Windows x64 的含 SDK 发行包。示例目录 `C:\sdk\vlc-3.0.21` 下面应直接包含 `sdk\include\vlc\vlc.h`、`libvlc.dll`、`libvlccore.dll`、`plugins`、`AUTHORS.txt` 和 `COPYING.txt`。
- 解压包含 libx264 和 AAC 编码器的 FFmpeg Windows x64 静态工具包。示例目录 `C:\sdk\ffmpeg\bin` 下面应有 `ffmpeg.exe`、`ffprobe.exe`，其父目录应有该发行包原始的 `LICENSE.txt`。使用其他文件布局时，需相应适配构建脚本。预览使用 libVLC，无需 FFplay。

版本和下载入口见[第三方组件](../THIRD_PARTY.md)。

## 3. 编译并运行

```powershell
.\build.ps1 -VlcRoot C:\sdk\vlc-3.0.21 -FfmpegBin C:\sdk\ffmpeg\bin -Output .\dist\QingJian
& ".\dist\QingJian\轻剪.exe"
```

生成目录包括 EXE、VLC DLL 和插件、FFmpeg 工具、文档、许可，以及可重新构建的 `source` 目录。换依赖版本时请指定新的空输出目录，以免混入旧插件。

## 4. 运行测试

在项目根目录运行时间线回归测试。该测试只依赖 C++ 编译器。正常退出码为 0。

```powershell
.\tests\run.ps1
```

验证播放和导出时，可生成一段 8 秒、带测试音的合成 MKV。以下命令在项目根目录执行。

```powershell
$ff = ".\dist\QingJian\tools\ffmpeg.exe"
& $ff -v error -f lavfi -i "testsrc2=size=640x360:rate=30" -f lavfi -i "sine=frequency=520:sample_rate=48000" -t 8 -c:v libx264 -preset ultrafast -c:a aac ".\dist\sample.mkv"
& ".\dist\QingJian\轻剪.exe" ".\dist\sample.mkv"
```

按空格播放，确认预览画面变化；再按空格，确认画面停住。保持默认的单轨剪辑，选择 V1，在约 2 秒处切开，删除右侧的视频片段。用 Ctrl+E 导出为 `dist\check.mp4`。前段应有画面，后段应是黑场，声音应持续到成片末尾。

```powershell
& ".\dist\QingJian\tools\ffprobe.exe" -v error -show_entries "stream=codec_name:format=duration" -of json ".\dist\check.mp4"
```

应看到 H.264、AAC，以及约 8 秒的成片时长。媒体帧率和容器时间基可能使时长相差少量帧。

## 5. 发布到 GitHub

把**源码包解压后的内容**放到仓库根目录，使 GitHub 能直接展示 README 和 MIT LICENSE。构建产物、第三方 SDK 和本地素材放在仓库外，或放进已忽略的目录。

如需提供 Windows 下载，在独立的空输出目录完成构建并验证后，按[第三方分发说明](../THIRD_PARTY.md)准备依赖材料。以下命令生成供 GitHub Release 上传的便携包和校验值。

```powershell
Compress-Archive -Path .\dist\QingJian -DestinationPath .\dist\QingJian-windows-x64.zip
Get-FileHash .\dist\QingJian-windows-x64.zip -Algorithm SHA256
```

发布前建议把 ZIP 解压到另一目录，从该目录启动并完成一次播放、暂停与导出。源代码 ZIP 和带媒体运行时的便携 ZIP 用途不同，请在 Release 中分别标记。
