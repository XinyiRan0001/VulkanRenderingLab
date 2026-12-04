param([string]$OutputDirectory='build/stop-review')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($release in @(180,224)){
        $directory=Join-Path $OutputDirectory "release-$release"
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
        $prefix=Join-Path $directory 'frame'
        $log=Join-Path $directory 'renderer.log'
        $count=$release+100
        & ./build/Release/VulkanRenderingLab.exe --workbench-walk-review --review-foot-lock --review-release-frame $release --frames $count --width 1280 --height 800 --capture-every-frame --capture $prefix *> $log
        if($LASTEXITCODE -ne 0){throw "Stop review failed: $release"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $release"}
        $video=Join-Path $OutputDirectory "release-$release.mp4"
        & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v $count -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart $video
        if($LASTEXITCODE -ne 0){throw "Stop video encoding failed: $release"}
        Write-Output "Recorded $video at 60 fps / normal simulation speed."
    }
    python tools/analyze-stop-review.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Stop review analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
