param(
    [string] $EngineRoot = "D:\UE 5.6.1"
)

$ErrorActionPreference = "Stop"

$editorCommand = Join-Path $EngineRoot "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$projectPath = (Resolve-Path (Join-Path $PSScriptRoot "..\TCGProject.uproject")).Path
$pythonScriptPath = (Resolve-Path (Join-Path $PSScriptRoot "build_requested_cards.py")).Path

if (-not (Test-Path -LiteralPath $editorCommand -PathType Leaf)) {
    throw "UnrealEditor-Cmd.exe was not found below EngineRoot: $EngineRoot"
}

& $editorCommand `
    $projectPath `
    -Unattended `
    -NoSplash `
    -NullRHI `
    -DDC-ForceMemoryCache `
    "-ExecutePythonScript=$pythonScriptPath" `
    -stdout `
    -FullStdOutLogOutput

if ($LASTEXITCODE -ne 0) {
    throw "Requested-card authoring failed with exit code $LASTEXITCODE"
}
