@echo off
rem Builds speedfx_demo.exe, which runs every design without the game, and menu_test.exe, which tests the menus.
setlocal
cd /d "%~dp0"
where cl >nul 2>&1 && goto have_cl
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%I\VC\Auxiliary\Build\vcvars64.bat" >nul
:have_cl
if "%KEROSENE_INCLUDE%"=="" set "KEROSENE_INCLUDE=%~dp0..\..\Kerosene\include"
cl /nologo /std:c++17 /O2 /W3 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /I"..\src" speedfx_demo.cpp ..\src\speedfx.cpp ..\src\hud_draw.cpp ..\src\hud_design.cpp /Fe:speedfx_demo.exe /link /NOLOGO user32.lib ole32.lib || exit /b 1
del *.obj 2>nul
cl /nologo /std:c++17 /O2 /W3 /EHsc /MT /utf-8 /D_CRT_SECURE_NO_WARNINGS /I"..\src" /I"%KEROSENE_INCLUDE%" menu_test.cpp ..\src\designs.cpp ..\src\hud_draw.cpp ..\src\hud_design.cpp /Fe:menu_test.exe /link /NOLOGO || exit /b 1
del *.obj 2>nul
