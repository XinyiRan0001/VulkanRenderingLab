@echo off
setlocal
cd /d "%~dp0"
if not exist "build\Release\VulkanRenderingLab.exe" (
    echo Build the Release target first. See README.md for build instructions.
    pause
    exit /b 1
)
"build\Release\VulkanRenderingLab.exe" --workbench %*
set "launchExit=%errorlevel%"
if not "%launchExit%"=="0" pause
exit /b %launchExit%
