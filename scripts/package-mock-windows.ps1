param(
    [Parameter(Mandatory)][string]$QtRoot,
    [Parameter(Mandatory)][string]$MingwBin,
    [Parameter(Mandatory)][string]$CMakeBin,
    [string]$StageRoot = [IO.Path]::GetTempPath(),
    [switch]$Screenshots,
    [string]$QtSourceRoot
)

$ErrorActionPreference = 'Stop'
& (Join-Path $PSScriptRoot 'package-windows.ps1') @PSBoundParameters
