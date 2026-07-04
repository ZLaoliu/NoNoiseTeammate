# 不吵队友 - 开发环境设置脚本
# 此脚本用于初始化开发环境
# 用法：在 PowerShell 中执行 .\setup-dev.ps1

$ErrorActionPreference = "Stop"
$projectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
Write-Host "项目根目录: $projectRoot" -ForegroundColor Cyan

# 1. 检查 MinGW 工具链
$mingwDir = "C:\mingw64"
if (-not (Test-Path "$mingwDir\bin\g++.exe")) {
    Write-Host "[错误] 未找到 MinGW 工具链: $mingwDir\bin\g++.exe" -ForegroundColor Red
    Write-Host "请先下载并解压 WinLibs MinGW-w64 到 $mingwDir" -ForegroundColor Yellow
    exit 1
}

# 2. 设置环境变量
$env:Path = "$mingwDir\bin;" + $env:Path
Write-Host "已添加 MinGW 到 PATH" -ForegroundColor Green

# 3. 显示工具版本
Write-Host "`n=== 工具版本 ===" -ForegroundColor Cyan
& "$mingwDir\bin\g++.exe" --version | Select-Object -First 1
& "$mingwDir\bin\cmake.exe" --version | Select-Object -First 1
& "$mingwDir\bin\gdb.exe" --version | Select-Object -First 1

# 4. 配置 CMake
Write-Host "`n=== 配置 CMake ===" -ForegroundColor Cyan
Set-Location $projectRoot
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER="$mingwDir/bin/g++.exe"

Write-Host "`n=== 开发环境已就绪 ===" -ForegroundColor Green
Write-Host "在 VSCode 中按 F5 启动调试" -ForegroundColor Yellow
Write-Host "或在终端执行: cmake --build build" -ForegroundColor Yellow