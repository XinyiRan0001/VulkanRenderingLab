param([string]$OutputDirectory='build/motion-review',[ValidateSet('All','Stairs')][string]$Only='All')
$ErrorActionPreference='Stop'
Push-Location "$PSScriptRoot/.."
$oldLayers=$env:VK_INSTANCE_LAYERS
$oldSync=$env:VK_LAYER_VALIDATE_SYNC
try {
    $encoder=(Get-Command ffmpeg -ErrorAction Stop).Source
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
    $env:VK_LAYER_VALIDATE_SYNC='1'
    foreach($case in @(
        @{Name='walk-source';Mode='--workbench-walk-review';Frames=360;Lock=$false},
        @{Name='stairs';Mode='--workbench-stairs-review';Frames=330;Lock=$false},
        @{Name='walk-grounded';Mode='--workbench-walk-review';Frames=360;Lock=$true}
    )){
        if($Only -eq 'Stairs' -and $case.Name -ne 'stairs'){continue}
        $directory=Join-Path $OutputDirectory $case.Name
        New-Item -ItemType Directory -Force -Path $directory | Out-Null
        $prefix=Join-Path $directory 'frame'
        $log=Join-Path $directory 'renderer.log'
        $arguments=@($case.Mode,'--frames',$case.Frames,'--width','1280','--height','800','--capture-every-frame','--capture',$prefix)
        if($case.Lock){$arguments+='--review-foot-lock'}
        & ./build/Release/VulkanRenderingLab.exe @arguments *> $log
        if($LASTEXITCODE -ne 0){throw "Motion review failed: $($case.Name)"}
        if(Select-String -LiteralPath $log -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet){throw "Vulkan validation failed: $($case.Name)"}
        $video=Join-Path $OutputDirectory ($case.Name+'.mp4')
        & $encoder -hide_banner -loglevel error -y -framerate 60 -start_number 0 -i ($prefix+'.frame%d.png') -frames:v $case.Frames -c:v libx264 -preset fast -crf 20 -pix_fmt yuv420p -movflags +faststart $video
        if($LASTEXITCODE -ne 0){throw "Video encoding failed: $($case.Name)"}
        Write-Output "Recorded $video at simulation cadence 60 fps."
    }
    python tools/analyze-motion-review.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Motion trace analysis failed'}
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers
    $env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
