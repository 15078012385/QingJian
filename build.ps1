param(
    [Parameter(Mandatory)][string]$VlcRoot,
    [Parameter(Mandatory)][string]$FfmpegBin,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference='Stop'
$Output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$VlcRoot = (Resolve-Path -LiteralPath $VlcRoot).Path
$FfmpegBin = (Resolve-Path -LiteralPath $FfmpegBin).Path
if ([IO.Directory]::Exists($Output) -and (Get-ChildItem -LiteralPath $Output -Force | Select-Object -First 1)) {
    throw 'Use a new or empty output directory.'
}
Push-Location $PSScriptRoot
try {
    if (!(Test-Path "$VlcRoot/sdk/include/vlc/vlc.h")) {throw 'VLC x64 development kit required'}
    New-Item -ItemType Directory -Path $Output -Force | Out-Null
    $object=Join-Path $env:TEMP ("quickcut-"+[guid]::NewGuid()+".o")
    $exe=$object+".exe"
    try {
        windres app.rc -O coff -o $object
        if ($LASTEXITCODE) {throw 'Icon compilation failed'}
        g++ -std=c++20 -O2 -municode -mwindows -static -DUNICODE -D_UNICODE -DNOMINMAX "-I$VlcRoot/sdk/include" main.cpp $object "$VlcRoot/libvlc.dll" -lshell32 -lcomdlg32 -lgdi32 -luser32 -o $exe
        if ($LASTEXITCODE) {throw 'C++ compilation failed'}
        Move-Item -LiteralPath $exe -Destination "$Output/轻剪.exe" -Force
    } finally {
        foreach ($temp in $object,$exe) {
            if (Test-Path -LiteralPath $temp) { Remove-Item -LiteralPath $temp }
        }
    }
    Copy-Item "$VlcRoot/libvlc.dll","$VlcRoot/libvlccore.dll" $Output
    $tools=New-Item -ItemType Directory "$Output/tools" -Force
    Copy-Item "$FfmpegBin/ffmpeg.exe","$FfmpegBin/ffprobe.exe" $tools
    $plugins=New-Item -ItemType Directory "$Output/plugins" -Force
    foreach($name in 'access','audio_filter','audio_mixer','audio_output','codec','demux','packetizer','stream_filter','video_chroma','video_filter','video_output','text_renderer','misc'){
        Copy-Item "$VlcRoot/plugins/$name" $plugins -Recurse -Force
    }
    $licenses=New-Item -ItemType Directory "$Output/licenses" -Force
    Copy-Item "$VlcRoot/COPYING.txt" "$licenses/VLC-COPYING.txt"
    Copy-Item "$VlcRoot/AUTHORS.txt" "$licenses/VLC-AUTHORS.txt"
    Copy-Item "$FfmpegBin/../LICENSE.txt" "$licenses/FFmpeg-LICENSE.txt"
    foreach ($name in 'README.md','LICENSE','THIRD_PARTY.md','docs') {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $name) -Destination $Output -Recurse
    }
    $sources=New-Item -ItemType Directory "$Output/source" -Force
    foreach($file in 'main.cpp','timeline.hpp','preview.hpp','media.hpp','app.rc','app.ico','build.ps1','README.md','LICENSE','THIRD_PARTY.md','.gitignore','docs','tests'){
        Copy-Item (Join-Path $PSScriptRoot $file) $sources -Recurse -Force
    }
} finally { Pop-Location }
