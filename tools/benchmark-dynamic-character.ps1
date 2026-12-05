param(
    [string]$OutputDirectory='build/dynamic-character-ray',
    [ValidateRange(12,600)][int]$ValidationFrames=60,
    [ValidateRange(1,10000)][int]$Warmup=300,
    [ValidateRange(2,10000)][int]$Samples=1000,
    [ValidateRange(1,20)][int]$Repeats=3,
    [switch]$ValidateOnly,
    [switch]$BenchmarkOnly
)
$ErrorActionPreference='Stop'
if($ValidateOnly -and $BenchmarkOnly){throw 'Choose at most one phase selector'}
$oldLayers=$env:VK_INSTANCE_LAYERS;$oldSync=$env:VK_LAYER_VALIDATE_SYNC
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    if((!$BenchmarkOnly -and (Get-ChildItem -LiteralPath $OutputDirectory -Filter 'validate-*.log')) -or
       (!$ValidateOnly -and (Get-ChildItem -LiteralPath $OutputDirectory -Filter 'timing-*.csv'))){
        throw 'Capture files already exist. Choose a new OutputDirectory to avoid mixing runs.'
    }
    git rev-parse HEAD | Set-Content (Join-Path $OutputDirectory 'commit.txt')
    git diff | Set-Content (Join-Path $OutputDirectory 'working-tree.patch')
    $common=@('--ray-query-scene','--animated-scene','assets/models/character/final.glb',
        '--animation','walking','--skinning','linear','--no-animation-panel','--paused',
        '--ray-gather','dynamic','--ray-reflections','on')
    # --paused freezes lighting; authored animation continues at fixed 1/60 s.
    foreach($layout in @('combined','split')){
        if(!$BenchmarkOnly){
            $env:VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation';$env:VK_LAYER_VALIDATE_SYNC='1'
            foreach($operation in @('refit','rebuild')){
                $prefix=Join-Path $OutputDirectory "validate-$layout-$operation"
                & ./build/Release/VulkanRenderingLab.exe @common --ray-blas $layout --ray-blas-operation $operation --verify-skinning --verify-ray-query --width 641 --height 361 --frames $ValidationFrames --capture-frame ($ValidationFrames-1) --capture "$prefix.png" *> "$prefix.log"
                if($LASTEXITCODE -ne 0){throw "Validation failed: $prefix.log"}
            }
        }
        if(!$ValidateOnly){
            # Diagnostic readbacks and validation layers stay out of timings.
            $env:VK_INSTANCE_LAYERS=$null;$env:VK_LAYER_VALIDATE_SYNC=$null
            for($repeat=1;$repeat -le $Repeats;++$repeat){
                $operations=@('refit','rebuild');if($repeat%2 -eq 0){[array]::Reverse($operations)}
                foreach($operation in $operations){
                    $prefix=Join-Path $OutputDirectory "timing-$layout-$operation-$repeat"
                    & ./build/Release/VulkanRenderingLab.exe @common --ray-blas $layout --ray-blas-operation $operation --width 1280 --height 720 --ray-timing "$prefix.csv" --ray-warmup $Warmup --ray-measure $Samples *> "$prefix.log"
                    if($LASTEXITCODE -ne 0){throw "Timing failed: $prefix.log"}
                    $metadata=Get-Content -LiteralPath "$prefix.csv" -TotalCount 1
                    if($metadata -notmatch "blasOperation=$operation\b" -or $metadata -notmatch "blas=$layout\b" -or $metadata -notmatch 'animationPlaying=1\b'){
                        throw "Timing workload metadata mismatch: $prefix.csv"
                    }
                }
            }
        }
    }
    if(!$BenchmarkOnly){
        & python tools/analyze-dynamic-character.py $OutputDirectory --frames $ValidationFrames
        if($LASTEXITCODE -ne 0){throw 'Dynamic geometry/image validation failed'}
    }
    if(!$ValidateOnly){
        & python tools/summarize-ray-timings.py (Join-Path $OutputDirectory 'timing-*.csv') | Set-Content (Join-Path $OutputDirectory 'summary.csv')
        if($LASTEXITCODE -ne 0){throw 'Timing sample validation failed'}
    }
} finally {
    $env:VK_INSTANCE_LAYERS=$oldLayers;$env:VK_LAYER_VALIDATE_SYNC=$oldSync
    Pop-Location
}
