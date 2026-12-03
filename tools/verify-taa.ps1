param([string]$OutputDirectory='build/taa-validation')
$ErrorActionPreference='Stop'
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    '{"status":"running"}' | Set-Content -LiteralPath (Join-Path $OutputDirectory 'report.json') -Encoding utf8
    $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
    $common=@('--animated-scene','assets/models/character/character.glb','--animation','Hello','--paused','--no-animation-panel','--taa','on','--width','321','--height','181')
    function Run($name,$arguments){
        $prefix=Join-Path $OutputDirectory $name
        & .\build\Release\VulkanRenderingLab.exe @common @arguments --taa-dump $prefix *> "$prefix.log"
        if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw "TAA run failed: $name"}
        Write-Output "Passed $name"
    }
    Run 'static' @('--frames','32','--animation-time','.52','--capture-frame','31','--capture',(Join-Path $OutputDirectory 'static.png'))
    Run 'moving' @('--frames','24','--camera-sweep','2','--capture-frame','23','--capture',(Join-Path $OutputDirectory 'moving.png'))
    Run 'cut' @('--frames','8','--camera-sweep','35')
    Run 'cycle' @('--frames','12','--animation-time','.52','--taa-cycle-test')
    Run 'cycle-resize' @('--frames','12','--animation-time','.52','--taa-cycle-test','--resize-after','5','--resize-width','333','--resize-height','191')
    $disabled=@(Get-ChildItem -LiteralPath $OutputDirectory -Filter 'cycle-resize.generation1.frame*.json' | Where-Object {$_.BaseName -match 'frame[123]$'})
    if($disabled.Count -ne 3){throw 'Missing disabled TAA frames after resize'}
    foreach($path in $disabled){$meta=Get-Content -LiteralPath $path.FullName -Raw | ConvertFrom-Json;if($meta.history_valid -ne 0 -or $meta.jitter[0] -ne 0 -or $meta.jitter[1] -ne 0){throw 'Resize re-enabled disabled TAA'}}
    Run 'reset' @('--frames','12','--animation-time','.52','--taa-reset-frame','6')
    Run 'ray' @('--frames','8','--ray-query-scene','--animation-time','.52','--verify-motion','--ssao')
    Run 'motion-check' @('--frames','8','--verify-motion','--ssao')
    Run 'reference' @('--frames','1','--animation-time','.52','--taa-jitter','off','--width','1284','--height','724')
    $prefix=Join-Path $OutputDirectory 'opaque'
    & .\build\Release\VulkanRenderingLab.exe --no-workbench --taa on --paused --frames 8 --width 321 --height 181 --taa-dump $prefix *> "$prefix.log"
    if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw 'TAA motion-only prepass failed'}
    $prefix=Join-Path $OutputDirectory 'off'
    & .\build\Release\VulkanRenderingLab.exe @common --taa off --frames 1 --animation-time .52 --capture "$prefix.png" *> "$prefix.log"
    if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw 'TAA-off baseline failed'}
    $prefix=Join-Path $OutputDirectory 'workbench'
    & .\build\Release\VulkanRenderingLab.exe --workbench --taa on --frames 12 --resize-after 6 --resize-width 1000 --resize-height 640 --capture-frame 11 --capture "$prefix.png" *> "$prefix.log"
    if($LASTEXITCODE -ne 0 -or (Select-String -Path "$prefix.log" -Pattern 'VUID-|SYNC-HAZARD|Validation Error|Application error' -Quiet)){throw 'TAA workbench/resize failed'}
    python tools/analyze-taa.py $OutputDirectory
    if($LASTEXITCODE -ne 0){throw 'Independent TAA analysis failed'}
} catch {
    @{status='failed';error=$_.Exception.Message} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $OutputDirectory 'report.json') -Encoding utf8
    throw
} finally {$env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync;Pop-Location}
