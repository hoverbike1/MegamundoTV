@echo off
setlocal
set "ROOT=%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio C++ Build Tools are required to build from source.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist "%ROOT%bin" mkdir "%ROOT%bin"
if not exist "%ROOT%build" mkdir "%ROOT%build"
cl /nologo /LD /MT /O2 /EHsc /std:c++17 /Fo"%ROOT%build\channel.obj" /Fe"%ROOT%bin\megamundo-tv.asi" "%ROOT%src\channel_loop.cpp" /link /INCREMENTAL:NO mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib user32.lib /IMPLIB:"%ROOT%build\channel.lib"
if errorlevel 1 exit /b 1
cl /nologo /LD /MT /O2 /EHsc /Fo"%ROOT%build\inactive.obj" /Fe"%ROOT%bin\inactive.asi" "%ROOT%src\inactive.cpp" /link /INCREMENTAL:NO /IMPLIB:"%ROOT%build\inactive.lib"
if errorlevel 1 exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /Fo"%ROOT%build\check-media.obj" /Fe"%ROOT%build\check-media.exe" "%ROOT%tests\check_channel_media.cpp" /link /INCREMENTAL:NO mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib
if errorlevel 1 exit /b 1
cl /nologo /MT /O2 /EHsc /std:c++17 /Fo"%ROOT%build\check-audio.obj" /Fe"%ROOT%build\check-audio.exe" "%ROOT%tests\check_channel_audio.cpp" /link /INCREMENTAL:NO mfplat.lib mfreadwrite.lib mfuuid.lib ole32.lib
if errorlevel 1 exit /b 1
for %%T in (tracker pcm) do (
  cl /nologo /MT /O2 /EHsc /std:c++17 /Fo"%ROOT%build\check-%%T.obj" /Fe"%ROOT%build\check-%%T.exe" "%ROOT%tests\check_%%T.cpp" /link /INCREMENTAL:NO
  if errorlevel 1 exit /b 1
  "%ROOT%build\check-%%T.exe"
  if errorlevel 1 exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%ROOT%write-manifest.ps1"
exit /b %errorlevel%
