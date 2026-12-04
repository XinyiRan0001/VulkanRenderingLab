param([string]$OutputDirectory='build/start-review',[ValidateSet('Start','Turn')][string]$Mode='Start')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    $prefix=Join-Path $OutputDirectory 'frame'
    $log=Join-Path $OutputDirectory 'renderer.log'
    $count=if($Mode -eq 'Turn'){408}else{432}
    $reviewFlag=if($Mode -eq 'Turn'){'--review-turn-stop'}else{'--review-start-stop'}
    & ./build/Release/VulkanRenderingLab.exe --workbench-walk-review --review-foot-lock $reviewFlag --frames $count --width 1280 --height 800 --capture-every-frame --capture $prefix *> $log
    if($LASTEXITCODE -ne 0){throw 'Start review failed'}
    if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw 'Vulkan validation failed'}
    $video=Join-Path $OutputDirectory $(if($Mode -eq 'Turn'){'turn-stop.mp4'}else{'start-stop.mp4'})
    & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v $count -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart $video
    if($LASTEXITCODE -ne 0){throw 'Start review encoding failed'}
    python tools/analyze-start-review.py $OutputDirectory $Mode
    if($LASTEXITCODE -ne 0){throw 'Start review trace checks failed'}
    Write-Output "Recorded $video at 60 fps / normal simulation speed."
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
