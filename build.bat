@echo off
setlocal
set "SRC=%~dp0"
set "OUT=%LOCALAPPDATA%\Milkman"
if not "%~1"=="" set "OUT=%~f1"
set "FX=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%v in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%v\VC\Auxiliary\Build\vcvars64.bat"
if not defined VCVARS (
  echo Install Visual Studio Build Tools with Desktop development with C++ and Windows SDK.
  exit /b 1
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
if not exist "%OUT%" mkdir "%OUT%"
set "WORK=%TEMP%\Milkman-build-%RANDOM%-%RANDOM%"
mkdir "%WORK%" || exit /b 1
pushd "%WORK%" || exit /b 1
set "RESULT=1"
"%FX%\csc.exe" /nologo /target:winexe /platform:anycpu /optimize+ /codepage:65001 /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /out:Panel.exe "%SRC%Layout.cs" "%SRC%Core.cs" "%SRC%Ui.cs" "%SRC%Form.cs"
if errorlevel 1 goto done
rc /nologo /i "%SRC%." /fo Milkman.res "%SRC%Milkman.rc"
if errorlevel 1 goto done
rem Use the Windows 10+ system UCRT; keep the VC runtime static (no redistributable).
cl /nologo /std:c++17 /utf-8 /W4 /O1 /MT /EHsc /I"%FX%" "%SRC%Startup.cpp" Milkman.res ^
  /link /SUBSYSTEM:WINDOWS /OUT:"%OUT%\Milkman.exe" /NODEFAULTLIB:libucrt.lib ucrt.lib ^
  user32.lib gdi32.lib advapi32.lib ole32.lib oleaut32.lib delayimp.lib /DELAYLOAD:ole32.dll /DELAYLOAD:oleaut32.dll
if errorlevel 1 goto done
set "RESULT=0"
echo Build OK: %OUT%\Milkman.exe
:done
if /i not "%CD%"=="%WORK%" exit /b 1
popd
rmdir /s /q "%WORK%"
exit /b %RESULT%
