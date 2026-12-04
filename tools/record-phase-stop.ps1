param([string]$OutputDirectory='build/phase-stop-review')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$previousLayers=$env:VK_INSTANCE_LAYERS
$previousSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($release in @(108,144)){
        $directory=Join-Path $OutputDirectory "release-$release"
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
        $prefix=Join-Path $directory 'frame'
        $log=Join-Path $directory 'renderer.log'
        & ./build/Release/VulkanRenderingLab.exe --workbench-walk-review --review-phase-stop --review-release-frame $release --frames 300 --width 1280 --height 800 --capture-every-frame --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Phase stop recording failed: $release"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation failed: $release"}
        & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v 300 -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart (Join-Path $OutputDirectory "release-$release.mp4")
        if($LASTEXITCODE -ne 0){throw "Encoding failed: $release"}
    }
} finally {
    $env:VK_INSTANCE_LAYERS=$previousLayers
    $env:VK_LAYER_VALIDATE_SYNC=$previousSync
    Pop-Location
}
