[CmdletBinding()]
param(
    [string]$Path = '',
    [int]$MaxBytes = 32768
)

$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($Path)) {
    $Path = Join-Path $PSScriptRoot '..\AGENTS.md'
}
$resolved = (Resolve-Path -LiteralPath $Path).Path
$bytes = [IO.File]::ReadAllBytes($resolved)
$size = $bytes.Length

if ($size -gt $MaxBytes) {
    Write-Host ("FAIL: {0} is {1} bytes; limit is {2} bytes." -f $resolved, $size, $MaxBytes)
    Write-Host 'Move details to their owner documentation and leave the normative rule and a link in AGENTS.md.'
    exit 1
}

Write-Host ("OK: {0} is {1} bytes (limit {2} bytes)." -f $resolved, $size, $MaxBytes)
exit 0
