param([string]$OutputDirectory='build/launcher-validation')
$ErrorActionPreference='Stop'
$projectRoot=Split-Path -Parent $PSScriptRoot
$output=Join-Path $projectRoot $OutputDirectory
New-Item -ItemType Directory -Force -Path $output | Out-Null
$launcher=Join-Path $projectRoot 'Launch Workbench.cmd'
$capture=Join-Path $output 'default.png'
$launcherLog=Join-Path $output 'launcher.log'
# Start from a different directory, as Explorer need not inherit the repo cwd.
Push-Location ([IO.Path]::GetTempPath())
try {
    '' | & $launcher --frames 12 --capture-frame 11 --capture $capture *> $launcherLog
    if($LASTEXITCODE -ne 0){throw "Launcher failed; see $launcherLog"}
    if(!(Test-Path -LiteralPath $capture)){throw 'Launcher did not render its default scene'}
} finally {Pop-Location}
Push-Location $projectRoot
try {
    $prefix=Join-Path $output 'review'
    $reviewLog=Join-Path $output 'review.log'
    & ./build/Release/VulkanRenderingLab.exe --workbench-walk-review --review-phase-stop --frames 6 --capture $prefix *> $reviewLog
    if($LASTEXITCODE -ne 0){throw "Motion review failed; see $reviewLog"}
    $rows=@(Import-Csv -LiteralPath ($prefix+'.motion.csv'))
    if($rows.Count -ne 6){throw 'Motion review did not write all CSV rows'}
    foreach($log in @($launcherLog,$reviewLog)){
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation failed: $log"}
    }
    Write-Output 'Launcher default scene and motion-review CSV passed.'
} finally {Pop-Location}
