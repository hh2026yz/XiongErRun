@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion

set "VSPATH="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" (
  for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
)

if not defined VSPATH (
  for %%d in (
    "%ProgramFiles%\Microsoft Visual Studio\2022\Community"
    "%ProgramFiles%\Microsoft Visual Studio\2022\Professional"
    "%ProgramFiles%\Microsoft Visual Studio\2022\Enterprise"
    "%ProgramFiles%\Microsoft Visual Studio\18\Community"
    "%ProgramFiles%\Microsoft Visual Studio\18\Professional"
    "%ProgramFiles%\Microsoft Visual Studio\18\Enterprise"
  ) do (
    if exist "%%~d\VC\Auxiliary\Build\vcvars64.bat" set "VSPATH=%%~d"
  )
)

if not defined VSPATH (
  echo [错误] 没有找到 Visual Studio 的 C/C++ 编译器^(cl.exe^)。
  echo        请安装 Visual Studio 的"使用 C++ 的桌面开发"工作负载。
  pause
  exit /b 1
)

echo 使用编译器环境: %VSPATH%
call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul

cl /nologo /W3 /O2 /utf-8 XiongErRun.c /link /SUBSYSTEM:WINDOWS user32.lib gdi32.lib
if errorlevel 1 (
  echo.
  echo [失败] 编译没有通过，请看上面的报错信息。
  pause
  exit /b 1
)

echo.
echo [成功] 已生成 XiongErRun.exe ，双击即可开始游戏。
pause
