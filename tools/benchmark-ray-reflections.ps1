param(
    [string]$OutputDirectory = "build/ray-benchmark",
    [int]$Warmup = 300,
    [int]$Samples = 1000,
    [int]$Repeats = 3,
    [double]$FixedPose = -1,
    [switch]$CompareGather,
    [switch]$CompareBlas,
    [switch]$CompareTriangleMemory,
    [switch]$CompareSkinningMemory,
    [switch]$CompareSkinningInputMemory,
    [switch]$CompareSkinningDeltaMemory,
    [switch]$FrameProfile,
    [switch]$CompareAoChain
)
$ErrorActionPreference = "Stop"
if ($Repeats -lt 1 -or $Repeats -gt 20) { throw "Repeats must be 1..20" }
if ($FixedPose -ge 0 -and $Warmup -lt 1) { throw "Fixed pose requires at least one warmup frame" }
if ($CompareGather -and $FixedPose -ge 0) { throw "Gather comparison uses animated playback. Omit FixedPose." }
if ($CompareBlas -and ($CompareGather -or $FixedPose -ge 0)) { throw "BLAS comparison requires animated playback and cannot combine other comparisons" }
if ($CompareTriangleMemory -and ($CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "Triangle memory comparison cannot combine other comparisons" }
if ($CompareSkinningMemory -and ($CompareTriangleMemory -or $CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "Skinning memory comparison cannot combine other comparisons" }
if ($CompareSkinningInputMemory -and ($CompareSkinningMemory -or $CompareTriangleMemory -or $CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "Skinning input comparison cannot combine other comparisons" }
if ($CompareSkinningDeltaMemory -and ($CompareSkinningInputMemory -or $CompareSkinningMemory -or $CompareTriangleMemory -or $CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "Skinning delta comparison cannot combine other comparisons" }
if ($FrameProfile -and ($CompareSkinningDeltaMemory -or $CompareSkinningInputMemory -or $CompareSkinningMemory -or $CompareTriangleMemory -or $CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "Frame profile cannot combine other comparisons" }
if ($CompareAoChain -and ($FrameProfile -or $CompareSkinningDeltaMemory -or $CompareSkinningInputMemory -or $CompareSkinningMemory -or $CompareTriangleMemory -or $CompareBlas -or $CompareGather -or $FixedPose -ge 0)) { throw "AO chain comparison cannot combine other comparisons" }
$projectRoot = Split-Path -Parent $PSScriptRoot
Push-Location -LiteralPath $projectRoot
try {
    New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
    git rev-parse HEAD | Set-Content (Join-Path $OutputDirectory "commit.txt")
    git diff | Set-Content (Join-Path $OutputDirectory "working-tree.patch")
    for ($repeat = 1; $repeat -le $Repeats; ++$repeat) {
        $modes = if ($FixedPose -ge 0) { @("every-frame", "reuse") } else { @("on", "off") }
        if ($CompareGather) { $modes = @("all", "dynamic") }
        if ($CompareBlas) { $modes = @("combined", "split") }
        if ($CompareTriangleMemory) { $modes = @("host", "device") }
        if ($CompareSkinningMemory) { $modes = @("host", "device") }
        if ($CompareSkinningInputMemory) { $modes = @("host", "device") }
        if ($CompareSkinningDeltaMemory) { $modes = @("host", "device") }
        if ($FrameProfile) { $modes = @("current") }
        if ($CompareAoChain) {
            $aoModes = @("on", "prepass", "off")
            $start = ($repeat - 1) % 3
            $modes = @($aoModes[$start], $aoModes[($start + 1) % 3], $aoModes[($start + 2) % 3])
        } elseif ($repeat % 2 -eq 0) { [array]::Reverse($modes) }
        foreach ($mode in $modes) {
            $prefix = Join-Path $OutputDirectory "reflections-$mode-$repeat"
            $modeArguments = @("--ray-reflections", $mode, "--ray-gather", "all", "--ray-triangle-memory", "host")
            if ($CompareGather) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", $mode, "--ray-triangle-memory", "host")
            }
            if ($CompareBlas) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", $mode, "--ray-triangle-memory", "host")
            }
            if ($CompareTriangleMemory) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", "combined", "--ray-triangle-memory", $mode)
            }
            if ($FixedPose -ge 0) {
                $poseText = $FixedPose.ToString("R", [System.Globalization.CultureInfo]::InvariantCulture)
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "all", "--ray-update-mode", $mode, "--animation-time", $poseText, "--ray-triangle-memory", "host")
            }
            if ($CompareSkinningMemory) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", "combined", "--ray-triangle-memory", "device", "--skinning-output-memory", $mode)
            } elseif ($CompareSkinningInputMemory) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", "combined", "--ray-triangle-memory", "device", "--skinning-output-memory", "device", "--skinning-input-memory", $mode)
            } elseif ($CompareSkinningDeltaMemory) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", "combined", "--ray-triangle-memory", "device", "--skinning-output-memory", "device", "--skinning-input-memory", "device", "--skinning-delta-memory", $mode)
            } elseif ($FrameProfile -or $CompareAoChain) {
                $modeArguments = @("--ray-reflections", "on", "--ray-gather", "dynamic", "--ray-blas", "combined", "--ray-triangle-memory", "device", "--skinning-output-memory", "device", "--skinning-input-memory", "device", "--skinning-delta-memory", "device")
                if ($CompareAoChain) {
                    $aoOptions = @{
                        on = "--ssao"
                        prepass = "--prepass"
                        off = "--no-ssao"
                    }
                    $modeArguments += @($aoOptions[$mode], "--ao-temporal", "off", "--ao-resolution", "full", "--ao-sampling", "fixed")
                }
            } else {
                $modeArguments += @("--skinning-output-memory", "host")
            }
            if (!$CompareSkinningInputMemory -and !$CompareSkinningDeltaMemory -and !$FrameProfile -and !$CompareAoChain) {
                $modeArguments += @("--skinning-input-memory", "host")
            }
            if (!$CompareSkinningDeltaMemory -and !$FrameProfile -and !$CompareAoChain) {
                $modeArguments += @("--skinning-delta-memory", "host")
            }
            & .\build\Release\VulkanRenderingLab.exe --ray-query-scene `
                --animated-scene assets/models/character/character.glb --animation Hello `
                @modeArguments --ray-timing "$prefix.csv" `
                --ray-warmup $Warmup --ray-measure $Samples *> "$prefix.log"
            if ($LASTEXITCODE -ne 0) { throw "Ray benchmark failed. See $prefix.log" }
        }
    }
} finally { Pop-Location }
