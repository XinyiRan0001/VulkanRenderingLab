param([string]$OutputDirectory='build/mirror-tool-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $prefix=Join-Path $OutputDirectory 'panel'
    $log="$prefix.log"
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    & './build/Release/VulkanRenderingLab.exe' --workbench-mirror-test --width 1600 --height 1000 --capture $prefix *> $log
    if($LASTEXITCODE -ne 0 -or (Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "Mirror tool failed: $log"}
    python tools/analyze-mirror-tool.py $prefix
    if($LASTEXITCODE -ne 0){throw 'Mirror tool image comparison failed'}
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync;Pop-Location}
