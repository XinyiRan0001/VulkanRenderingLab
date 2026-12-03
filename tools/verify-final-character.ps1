param([string]$OutputDirectory='build/final-character-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $asset='assets/models/character/final.glb'
    foreach($test in @('AnimationRigTests','LegIKTests','CharacterLocomotionTests')){
        & ".\build\Release\$test.exe" $asset *> (Join-Path $OutputDirectory "$test.log")
        if($LASTEXITCODE -ne 0){throw "New character CPU check failed: $test"}
    }
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($case in @(
        @{name='walking';clip='walking';frames=120;extra=@('--verify-skinning','--verify-ray-query')},
        @{name='walking-entry';clip='walkingEntry';frames=8;extra=@('--verify-skinning')},
        @{name='walking-idle';clip='walkingIdle';frames=8;extra=@('--verify-skinning')})){
        $prefix=Join-Path $OutputDirectory $case.name
        & .\build\Release\VulkanRenderingLab.exe --ray-query-scene --animated-scene $asset --animation $case.clip --paused --no-animation-panel --width 641 --height 361 --frames $case.frames --capture-frame ($case.frames-1) --capture "$prefix.png" @($case.extra) *> "$prefix.log"
        if($LASTEXITCODE -ne 0){throw "New character GPU check failed: $($case.name)"}
    }
    $prefix=Join-Path $OutputDirectory 'workbench'
    & .\build\Release\VulkanRenderingLab.exe --workbench --frames 12 --capture-frame 11 --capture "$prefix.png" *> "$prefix.log"
    if($LASTEXITCODE -ne 0){throw 'New default workbench failed'}
    Get-ChildItem -LiteralPath $OutputDirectory -Filter '*.log' | ForEach-Object {
        if(Select-String -LiteralPath $_.FullName -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation error: $($_.Name)"}
    }
    & .\tools\verify-rough-workbench.ps1 -OutputDirectory (Join-Path $OutputDirectory 'rough') *> (Join-Path $OutputDirectory 'rough.log')
    if($LASTEXITCODE -ne 0){throw 'New rough comparison character failed'}
    Write-Output 'final.glb animation/IK/controller, GPU skinning, ray updates, default workbench and rough comparisons passed.'
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync;Pop-Location}
