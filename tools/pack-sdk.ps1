# Packs the YurbaNative SDK: yurba-native.lib with every static library of the engine (V8 included), yurba-pack,
# yurba-native.dll with yurba-native-client, ANGLE, the headers, a CMake config and the Notes sample, into
# dist\sdk\YurbaNative-sdk-<version>.zip.
# Build the preset first. The engine's libraries and their order come from the link line of the Notes sample.
param([string]$Preset = 'x64-release', [string]$Version = '', [string]$Out = '')

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$workspace = Split-Path $root
$embed = Join-Path $workspace 'YurbaEmbed'
if ($Preset -notlike 'x64*') { throw 'YurbaNative SDK: x64 presets only' }
if (-not $Out) { $Out = Join-Path $root 'dist\sdk' }
if (-not $Version) {
    $api = (Select-String -Path (Join-Path $root 'include\yurba/native/c.h') -Pattern '#define YN_API_VERSION (\d+)').Matches[0].Groups[1].Value
    $Version = "$(Get-Date -Format 'yyyy.MM.dd')-api$api"
}

$name = "YurbaNative-sdk-$Version"
$stage = Join-Path $Out $name
if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }

function Put([string]$from, [string]$toDir, [string]$as = '') {
    if (-not (Test-Path -LiteralPath $from)) { throw "missing: $from" }
    $dir = Join-Path $stage $toDir
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $to = if ($as) { Join-Path $dir $as } else { $dir }
    Copy-Item -LiteralPath $from -Destination $to -Force
}

$build = Join-Path $root "build\$Preset"
$dist = Join-Path $root "dist\$Preset"

# the link line of yurba-native-notes.exe: libraries with a folder are the engine's, bare names are Windows'
$ninja = Get-Content -LiteralPath (Join-Path $build 'build.ninja')
$at = ($ninja | Select-String -Pattern '^build .*yurba-native-notes\.exe' | Select-Object -First 1).LineNumber
if (-not $at) { throw "no yurba-native-notes.exe in $build\build.ninja" }
$line = ($ninja[$at..($at + 20)] | Where-Object { $_ -match '^\s+LINK_LIBRARIES = ' } | Select-Object -First 1)
$engine = New-Object Collections.Generic.List[string]
$system = New-Object Collections.Generic.List[string]
foreach ($lib in (($line -replace '^\s+LINK_LIBRARIES = ', '') -split '\s+' | Where-Object { $_ })) {
    if ($lib -eq 'yurba-native.lib') { continue }
    if ($lib -match '[\\/]') {
        $file = Split-Path $lib -Leaf
        if ($engine -notcontains $file) { Put $lib 'lib\x64'; $engine.Add($file) }
    } elseif ($system -notcontains $lib) { $system.Add($lib) }
}
Put (Join-Path $build 'yurba-native.lib') 'lib\x64'
Put (Join-Path $build 'yurba-native-dll.lib') 'lib\x64'
Put (Join-Path $build 'yurba-native-client.lib') 'lib\x64'
Put (Join-Path $embed "build\$Preset\yurba-embed-client.lib") 'lib\x64'

# V8: jsb_v8.cpp asks for v8_monolith.lib by name; the folder is YURBA_V8_OUT of YurbaHTML-JS's build
$cache = Get-Content -LiteralPath (Join-Path $workspace "YurbaHTML-JS\build\$Preset\CMakeCache.txt")
$v8out = (($cache | Select-String -Pattern '^YURBA_V8_OUT:PATH=(.*)$').Matches[0].Groups[1].Value)
Put (Join-Path $v8out 'obj\v8_monolith.lib') 'lib\x64'

$text = "# Written by tools/pack-sdk.ps1: the engine's libraries in link order (in lib\x64) and the Windows libraries`n"
$text += "set(_yn_engine_libs`n    " + ($engine -join "`n    ") + ")`n"
$text += "set(_yn_system_libs " + ($system -join ' ') + ")`n"
New-Item -ItemType Directory -Force -Path (Join-Path $stage 'cmake') | Out-Null
[IO.File]::WriteAllText((Join-Path $stage 'cmake\YurbaNativeLibs.cmake'), $text, (New-Object Text.UTF8Encoding $false))

Put (Join-Path $dist 'yurba-pack.exe') 'bin\x64'
Put (Join-Path $dist 'yurba-native.dll') 'bin\x64'
Put (Join-Path $dist 'yurba-native.snapshot.bin') 'bin\x64'
# the DLL CRT the build put next to the DLL (Visual Studio's redist files, free to ship)
Get-ChildItem $dist -Filter *.dll | Where-Object Name -match '^(vcruntime|msvcp)140' | ForEach-Object { Put $_.FullName 'bin\x64' }
foreach ($dll in 'libEGL.dll', 'libGLESv2.dll') { Put (Join-Path $workspace "deps\angle\$dll") 'bin\x64' }

foreach ($h in 'yurba/native/native.h', 'yurba/native/client.h', 'yurba/native/types.h', 'yurba/native/c.h', 'yurba/native/native.d.ts') { Put (Join-Path $root "include\$h") (Split-Path "include\$h") }
foreach ($h in 'yurba/embed/embed.h', 'yurba/embed/bridge.h', 'yurba/embed/json.h') { Put (Join-Path $embed "include\$h") (Split-Path "include\$h") }

Put (Join-Path $root 'sdk\cmake\YurbaNativeConfig.cmake') 'cmake'
Put (Join-Path $root 'cmake\YurbaNativeApp.cmake') 'cmake'
foreach ($f in 'YurbaSnapshot.cmake', 'WriteSnapshot.cmake') { Put (Join-Path $workspace "YurbaHTML-JS\cmake\$f") 'cmake' }
Put (Join-Path $root 'sdk\samples\CMakeLists.txt') 'samples'
foreach ($f in 'main.cpp', 'notes.rc', 'notes.ico') { Put (Join-Path $root "samples\notes\$f") 'samples\notes' }
Get-ChildItem (Join-Path $root 'samples\notes\ui') -File | ForEach-Object { Put $_.FullName 'samples\notes\ui' }
Put (Join-Path $root 'sdk\README.md') '.'
Put (Join-Path $root 'LICENSE') '.'
Put (Join-Path $root 'THIRD_PARTY_NOTICES.txt') '.'

$zip = Join-Path $Out "$name.zip"
if (Test-Path $zip) { Remove-Item -LiteralPath $zip -Force }
[IO.Compression.ZipFile]::CreateFromDirectory($stage, $zip, [IO.Compression.CompressionLevel]::Optimal, $true)
Write-Host ([string]::Format([Globalization.CultureInfo]::InvariantCulture, "{0}: {1:N0} MB ({2} engine libraries)", $zip,
    ((Get-Item $zip).Length / 1MB), $engine.Count + 1))
