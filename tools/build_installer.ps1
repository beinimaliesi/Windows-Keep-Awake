#Requires -Version 5.1
<#
.SYNOPSIS
    构建 Keep Awake 的 Windows 安装包（Inno Setup）。

.DESCRIPTION
    版本号取自 CMakeLists.txt 的 project() 声明，与 exe 内嵌的 VERSIONINFO 同源。
    产物：dist/KeepAwake-<version>-x64-setup.exe

.PARAMETER IsccPath
    ISCC.exe 路径。缺省依次尝试 $env:ISCC、PATH、Inno Setup 6 默认安装目录。

.PARAMETER SkipBuild
    跳过 CMake 构建，直接打包 build/vs2022-x64/Release/KeepAwake.exe。

.EXAMPLE
    ./tools/build_installer.ps1
#>
[CmdletBinding()]
param(
    [string]$IsccPath,
    [switch]$SkipBuild,
    [string]$Version
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version Latest

$repoRoot = Split-Path -Parent $PSScriptRoot
$exePath = Join-Path $repoRoot "build/vs2022-x64/Release/KeepAwake.exe"
$outputDir = Join-Path $repoRoot "dist"
$issPath = Join-Path $repoRoot "installer/keep-awake.iss"

if (-not $SkipBuild) {
    cmake --preset vs2022-x64
    if ($LASTEXITCODE -ne 0) { throw "CMake 配置失败（退出码 $LASTEXITCODE）" }
    cmake --build --preset vs2022-x64-release
    if ($LASTEXITCODE -ne 0) { throw "CMake 构建失败（退出码 $LASTEXITCODE）" }
}

if (-not (Test-Path $exePath)) {
    throw "未找到 $exePath；请先构建，或去掉 -SkipBuild"
}

$cmakeLists = Get-Content -Raw -Encoding UTF8 (Join-Path $repoRoot "CMakeLists.txt")
if ($cmakeLists -notmatch 'project\(\s*KeepAwake\s+VERSION\s+(\d+\.\d+\.\d+)') {
    throw "无法从 CMakeLists.txt 解析 project() 版本号"
}
$version = $Matches[1]
if ($Version -and $Version -ne $version) {
    throw "标签版本 $Version 与 CMakeLists.txt 版本 $version 不一致"
}

if (-not $IsccPath) {
    $candidates = @($env:ISCC)
    $command = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($command) { $candidates += $command.Source }
    foreach ($base in @(
            [Environment]::GetEnvironmentVariable("ProgramFiles(x86)"),
            $env:ProgramFiles,
            (Join-Path $env:LOCALAPPDATA "Programs"))) {
        if ($base) { $candidates += (Join-Path $base "Inno Setup 6/ISCC.exe") }
    }
    $IsccPath = $candidates | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
}
if (-not $IsccPath) {
    throw "未找到 ISCC.exe；请安装 Inno Setup 6，或用 -IsccPath 指定"
}

& $IsccPath "/DAppVersion=$version" "/DAppExe=$exePath" "/DOutputDir=$outputDir" $issPath
if ($LASTEXITCODE -ne 0) { throw "ISCC 编译失败（退出码 $LASTEXITCODE）" }

$installer = Join-Path $outputDir "KeepAwake-$version-x64-setup.exe"
if (-not (Test-Path $installer)) { throw "未找到安装包产物 $installer" }

Write-Host "安装包已生成：$installer"
