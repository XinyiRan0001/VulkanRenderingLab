param([string]$OutputDirectory='build/authored-baseline')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($case in @(
        @{Name='original-clip';Frames=150;Extra=@('--review-source-clip','--verify-skinning')},
        @{Name='authored-movement';Frames=360;Extra=@()}
    )){
        $directory=Join-Path $OutputDirectory $case.Name
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
        $prefix=Join-Path $directory 'frame'
        $log=Join-Path $directory 'renderer.log'
        & ./build/Release/VulkanRenderingLab.exe --workbench-walk-review --frames $case.Frames --width 1280 --height 800 --capture-every-frame --capture $prefix @($case.Extra) *> $log
        if($LASTEXITCODE -ne 0){throw "Authored baseline failed: $($case.Name)"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Validation failed: $($case.Name)"}
        $video=Join-Path $OutputDirectory ($case.Name+'.mp4')
        & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v $case.Frames -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart $video
        if($LASTEXITCODE -ne 0){throw "Encoding failed: $($case.Name)"}
        Write-Output "Recorded $video at original 1x cadence / 60 fps."
    }
    python tools/analyze-authored-baseline.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Authored baseline trace check failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
