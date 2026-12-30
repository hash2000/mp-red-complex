#Requires -Version 5.1
<#
.SYNOPSIS
	Включает локальные дампы Windows Error Reporting для приложения.

.DESCRIPTION
	WER — вторая линия после внешнего обработчика падений. Когда обработчик
	не подключился (приложение уже под отладчиком, упало до его запуска или
	сам обработчик недоступен), дамп для fast-fail и переполнения стека
	записывает WER. Приложение при следующем старте импортирует эти дампы
	в каталог отчётов профиля, и они попадают в диагностический архив.

	Настройка LocalDumps хранится в HKLM и требует прав администратора —
	поэтому это отдельный скрипт, а не действие приложения.

.EXAMPLE
	.\scripts\enable-wer-dumps.ps1

.EXAMPLE
	.\scripts\enable-wer-dumps.ps1 -DumpType 1 -DumpCount 5

.EXAMPLE
	.\scripts\enable-wer-dumps.ps1 -Remove
#>
[CmdletBinding()]
param(
	[string]$ExecutableName = 'RedComplexLauncher.exe',
	[string]$DumpFolder = (Join-Path $env:LOCALAPPDATA 'CrashDumps'),
	[ValidateSet(0, 1, 2)]
	[int]$DumpType = 2,
	[int]$DumpCount = 10,
	[switch]$Remove
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$principal = New-Object Security.Principal.WindowsPrincipal(
	[Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
	throw 'Нужны права администратора: LocalDumps настраивается в HKLM. Запустите PowerShell от имени администратора.'
}

$rootKey = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'
$applicationKey = Join-Path $rootKey $ExecutableName

if ($Remove) {
	if (Test-Path -LiteralPath $applicationKey) {
		Remove-Item -LiteralPath $applicationKey -Recurse -Force
		Write-Host ("Удалены настройки WER для {0}." -f $ExecutableName) -ForegroundColor Green
	}
	else {
		Write-Host ("Настроек WER для {0} нет." -f $ExecutableName)
	}
	exit 0
}

if (-not (Test-Path -LiteralPath $DumpFolder)) {
	New-Item -ItemType Directory -Path $DumpFolder -Force | Out-Null
}

New-Item -Path $applicationKey -Force | Out-Null
Set-ItemProperty -LiteralPath $applicationKey -Name 'DumpFolder' -Value $DumpFolder -Type ExpandString
Set-ItemProperty -LiteralPath $applicationKey -Name 'DumpType' -Value $DumpType -Type DWord
Set-ItemProperty -LiteralPath $applicationKey -Name 'DumpCount' -Value $DumpCount -Type DWord

$typeName = switch ($DumpType) {
	0 { 'custom' }
	1 { 'mini' }
	2 { 'full' }
}

Write-Host ''
Write-Host 'Локальные дампы WER включены.' -ForegroundColor Green
Write-Host ("  приложение: {0}" -f $ExecutableName)
Write-Host ("  каталог:    {0}" -f $DumpFolder)
Write-Host ("  тип:        {0} ({1})" -f $DumpType, $typeName)
Write-Host ("  хранить:    {0}" -f $DumpCount)
Write-Host ''
Write-Host 'Приложение импортирует эти дампы в каталог отчётов при следующем запуске.'
Write-Host 'Полный дамп (тип 2) занимает сотни мегабайт — при нехватке места используйте -DumpType 1.'
