param([string]$OutputDirectory='build/portfolio-acceptance')
$ErrorActionPreference='Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
$checks=@()
try {
    python tools/audit-publication.py
    if($LASTEXITCODE -ne 0){throw 'Publication audit failed'}
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $reportPath=Join-Path $OutputDirectory 'report.json'
    # A failed retry must not leave an older success report in place.
    $report=@{status='running';commit=(git rev-parse HEAD);checks=@()}
    $report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $reportPath -Encoding utf8
    cmake --build build --config Release *> (Join-Path $OutputDirectory 'build.log')
    if($LASTEXITCODE -ne 0){throw 'Release build failed'}
    ctest --test-dir build -C Release --output-on-failure *> (Join-Path $OutputDirectory 'ctest.log')
    if($LASTEXITCODE -ne 0){throw 'CTest failed'}
    $tests=Get-Content -LiteralPath (Join-Path $OutputDirectory 'ctest.log') -Raw
    if($tests -notmatch '100% tests passed, 0 tests failed out of (\d+)'){throw 'Missing CTest success summary'}
    $report.ctestTargets=[int]$Matches[1]
    $entryLog=Join-Path $OutputDirectory 'default-entry.log'
    $previousLayers=$env:VK_INSTANCE_LAYERS;$previousSync=$env:VK_LAYER_VALIDATE_SYNC
    try {
        $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
        & .\build\Release\VulkanRenderingLab.exe --workbench --frames 8 --capture-frame 7 --capture (Join-Path $OutputDirectory 'default-entry.png') *> $entryLog
        if($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath $entryLog -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw 'Default workbench entry failed'}
        if(!(Test-Path -LiteralPath (Join-Path $OutputDirectory 'default-entry.png'))){throw 'Default-entry capture missing'}
    } finally {$env:VK_INSTANCE_LAYERS=$previousLayers;$env:VK_LAYER_VALIDATE_SYNC=$previousSync}
    $checks+=@{name='default-entry';status='passed';artifacts=$entryLog}
    Write-Output 'Passed default-entry'
    foreach($case in @(
        @{name='showcases';script='tools/verify-workbench.ps1'},
        @{name='rough';script='tools/verify-rough-workbench.ps1'},
        @{name='visibility';script='tools/verify-visibility-workbench.ps1'},
        @{name='reflection-lab';script='tools/verify-reflection-lab.ps1'},
        @{name='mirror-tool';script='tools/verify-mirror-tool.ps1'})){
        $destination=Join-Path $OutputDirectory $case.name
        & (Join-Path '.' $case.script) -OutputDirectory $destination *> (Join-Path $OutputDirectory "$($case.name).log")
        if($LASTEXITCODE -ne 0){throw "Acceptance failed: $($case.name)"}
        $checks+=@{name=$case.name;status='passed';artifacts=$destination}
        Write-Output "Passed $($case.name)"
    }
    $report.status='passed'
    $report.executableSha256=(Get-FileHash -LiteralPath 'build/Release/VulkanRenderingLab.exe' -Algorithm SHA256).Hash
    $report.trackedChanges=@(git diff --name-only HEAD)
    $report.createdUtc=(Get-Date).ToUniversalTime().ToString('o')
    Write-Output "Portfolio acceptance passed. Report: $reportPath"
} catch {
    if($report){$report.status='failed';$report.error=$_.Exception.Message}
    throw
} finally {
    if($report){$report.checks=$checks;$report | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $reportPath -Encoding utf8}
    Pop-Location
}
