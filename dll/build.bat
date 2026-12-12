@echo off
rem Builds RankIcons.dll (32-bit) with zig cc.
rem Usage: build.bat [client system folder]   - the DLL and RankIcons.ini are copied there when given.
rem Needs: zig (https://ziglang.org) and Python 3 with pillow (the icons are embedded from icons\*.png).
rem Set ZIG to the full path of zig.exe if it is not in the PATH.
if "%ZIG%"=="" set ZIG=zig
set CLIENT=%~1

cd /d "%~dp0"
echo [1/3] Embedding the icons...
py -3 tools\mk_icons.py || goto :fail

echo [2/3] Compiling RankIcons.dll...
%ZIG% cc -target x86-windows-gnu -O2 -shared -Iminhook\include -o RankIcons.dll src\main.c minhook\buffer.c minhook\hook.c minhook\trampoline.c minhook\hde\hde32.c || goto :fail

if "%CLIENT%"=="" goto :done
echo [3/3] Copying to %CLIENT%...
copy /y RankIcons.dll "%CLIENT%\RankIcons.dll" || goto :fail
if not exist "%CLIENT%\RankIcons.ini" copy /y RankIcons.ini "%CLIENT%\RankIcons.ini"

:done
echo [OK] RankIcons.dll built.
exit /b 0

:fail
echo [ERROR] Build failed.
exit /b 1
