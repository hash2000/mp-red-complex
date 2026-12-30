@echo off
rem Portable RedComplex launcher.
rem
rem Usage:
rem   RedComplex.cmd                          start the application
rem   RedComplex.cmd --theme dark             start with a theme from Configurations
rem   RedComplex.cmd --application base       start with a yaml application
rem   RedComplex.cmd --system-check-reset     update the working configuration
rem                                           without deleting anything
rem   RedComplex.cmd --system-hard-reset      archive the working configuration
rem                                           and replace it with Configurations
rem   RedComplex.cmd /update-config           legacy alias of --system-check-reset
rem
rem On the first run the reference configuration (bootstrap.yaml, applications,
rem assets, stores) is copied to %LOCALAPPDATA%\Hash2000\red-complex.
rem All arguments are passed through to RedComplexLauncher.exe.
setlocal EnableExtensions

set "ROOT=%~dp0"
set "PROFILE=%LOCALAPPDATA%\Hash2000\red-complex"

if /i "%~1"=="/update-config" goto :update

if not exist "%PROFILE%\bootstrap.yaml" (
	echo [RedComplex] First run: copying the reference configuration to "%PROFILE%"
	call :copy_config
	if errorlevel 1 goto :copy_failed
)

rem A shortcut is the only way to show the application icon for a .cmd file:
rem Explorer draws the generic console icon otherwise. Created once, next to the
rem launcher, so the portable package gets a proper icon without shipping a
rem prebuilt .lnk whose absolute path would break after unpacking.
call :ensure_shortcut

start "" "%ROOT%RedComplexLauncher.exe" %*
exit /b 0

:update
echo [RedComplex] Copying the bundled configuration to "%PROFILE%"
call :copy_config
if errorlevel 1 goto :copy_failed
echo [RedComplex] Done. Databases in "%PROFILE%\data" were not touched.
exit /b 0

:copy_config
if not exist "%ROOT%Configurations\bootstrap.yaml" (
	echo [RedComplex] The Configurations folder is missing next to RedComplexLauncher.exe.
	exit /b 1
)
xcopy "%ROOT%Configurations" "%PROFILE%" /E /I /Y >nul
exit /b %errorlevel%

:ensure_shortcut
if not exist "%ROOT%RedComplex.ico" exit /b 0
if exist "%ROOT%RedComplex.lnk" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ws = New-Object -ComObject WScript.Shell; $s = $ws.CreateShortcut('%ROOT%RedComplex.lnk'); $s.TargetPath = '%ROOT%RedComplex.cmd'; $s.WorkingDirectory = '%ROOT%'; $s.IconLocation = '%ROOT%RedComplex.ico,0'; $s.Description = 'RedComplex'; $s.Save()" >nul 2>&1
if errorlevel 1 (
	echo [RedComplex] Could not create RedComplex.lnk; the application still starts.
) else (
	echo [RedComplex] Created RedComplex.lnk with the application icon.
)
exit /b 0

:copy_failed
echo [RedComplex] Failed to copy the configuration.
echo [RedComplex] Copy the Configurations folder to "%PROFILE%" manually.
pause
exit /b 1
