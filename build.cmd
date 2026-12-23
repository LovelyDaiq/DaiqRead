@echo off
setlocal
cd /d "%~dp0"
if not defined VSINSTALLDIR (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "READER_VS=%%i"
)
if defined READER_VS call "%READER_VS%\VC\Auxiliary\Build\vcvars32.bat"
if errorlevel 1 exit /b 1
msbuild Read.vcxproj /m /p:Configuration=Release /p:Platform=Win32 /p:OutDir=single-file\ %*
if errorlevel 1 exit /b 1
if not exist release mkdir release
copy /Y single-file\Read.exe release\DaiqRead.exe >nul
if errorlevel 1 exit /b 1
if not exist "F:\desktop\cs" mkdir "F:\desktop\cs"
copy /Y single-file\Read.exe "F:\desktop\cs\DaiqRead.exe" >nul
if errorlevel 1 exit /b 1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0publish-version.ps1"
if errorlevel 1 exit /b 1
echo Ready: release\DaiqRead.exe and F:\desktop\cs\DaiqRead.exe
