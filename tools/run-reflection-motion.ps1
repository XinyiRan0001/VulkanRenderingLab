param([switch]$Baseline,[ValidateRange(1,256)][int]$Samples=1,
      [ValidateSet('nearest','bilinear')][string]$History='nearest',
      [ValidateSet('auto','on','off')][string]$Support='auto',
      [ValidateSet('result','history','rejection','split','samples')][string]$View='result',
      [switch]$Adaptive,
      [ValidateSet('spatial','temporal')][string]$Score='temporal')
$ErrorActionPreference='Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $mode=if($Baseline){'off'}else{'on'}
    $sampling=if($Adaptive){'on'}else{'off'}
    & .\build\Release\VulkanRenderingLab.exe --reflection-motion-scene --reflection-hit-reprojection $mode --reflection-history-sampling $History --reflection-history-support $Support --reflection-samples $Samples --reflection-view $View --reflection-adaptive $sampling --reflection-adaptive-score $Score
    if($LASTEXITCODE -ne 0){throw 'Reflection motion experiment failed'}
} finally {Pop-Location}
