#Requires -Version 5.1
<#
.SYNOPSIS
	Пересобирает PNG и ICO значка из SVG.

.DESCRIPTION
	Собирает служебную цель IconGenerator — консольный инструмент на Qt Svg,
	который уже есть в зависимостях проекта, — и рендерит SVG в набор PNG,
	а затем упаковывает их в Windows ICO. Inkscape, ImageMagick и другие
	внешние редакторы не нужны.

	Обычная сборка приложения растровые файлы не пересобирает: PNG и ICO
	лежат в репозитории готовыми. Этот скрипт запускается вручную после
	правки SVG.

.PARAMETER Svg
	Исходный SVG. По умолчанию —
	src\Executable\RedComplexLauncher\assets\icons\red-complex.svg.

.PARAMETER OutputDirectory
	Каталог для PNG и ICO. По умолчанию — каталог исходного SVG.

.PARAMETER BuildDirectory
	Каталог сборки, где собрать IconGenerator. По умолчанию выбирается
	scripts\_common.ps1 (штатно build\x64-Clang-Debug).

.PARAMETER Sizes
	Список размеров PNG через запятую. ICO получает кадры до 256 px.

.PARAMETER NoBuild
	Не собирать IconGenerator, использовать уже собранный.

.EXAMPLE
	.\scripts\generate-icons.ps1

.EXAMPLE
	.\scripts\generate-icons.ps1 -Svg D:\art\new-icon.svg -OutputDirectory D:\art\out
#>
[CmdletBinding()]
param(
	[string]$Svg,

	[string]$OutputDirectory,

	[string]$BuildDirectory,

	[string]$Sizes = '16,20,24,32,40,48,64,128,256,512,1024',

	[switch]$NoBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot '_common.ps1')

$root = Get-RedComplexRepositoryRoot

if (-not $Svg) {
	$Svg = Join-Path $root 'src\Executable\RedComplexLauncher\assets\icons\red-complex.svg'
}
elseif (-not [IO.Path]::IsPathRooted($Svg)) {
	$Svg = Join-Path $root $Svg
}
if (-not (Test-Path -LiteralPath $Svg)) {
	throw "Не найден SVG '$Svg'."
}
$Svg = (Resolve-Path -LiteralPath $Svg).Path

if (-not $OutputDirectory) {
	$OutputDirectory = Split-Path -Parent $Svg
}
elseif (-not [IO.Path]::IsPathRooted($OutputDirectory)) {
	$OutputDirectory = Join-Path $root $OutputDirectory
}

$build = Resolve-RedComplexBuildDirectory -BuildDirectory $BuildDirectory

if (-not $NoBuild) {
	Write-Host "Сборка IconGenerator: $build"
	$exitCode = Invoke-RedComplexNativeCommand -FilePath 'cmake.exe' `
		-Arguments @('--build', $build, '--target', 'IconGenerator')
	if ($exitCode -ne 0) {
		throw "Не удалось собрать IconGenerator (код $exitCode)."
	}
}

$tool = Join-Path $build 'IconGenerator.exe'
if (-not (Test-Path -LiteralPath $tool)) {
	# При другой конфигурации CMake exe может лежать в подкаталоге цели.
	$found = Get-ChildItem -LiteralPath $build -Filter 'IconGenerator.exe' -File -Recurse -ErrorAction SilentlyContinue |
		Select-Object -First 1
	if ($found) {
		$tool = $found.FullName
	}
}
if (-not (Test-Path -LiteralPath $tool)) {
	throw "Не найден '$tool'. Соберите цель IconGenerator или уберите -NoBuild."
}

New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

Write-Host "SVG:     $Svg"
Write-Host "Размеры: $Sizes"
Write-Host "Каталог: $OutputDirectory"

$exitCode = Invoke-RedComplexNativeCommand -FilePath $tool `
	-Arguments @('--svg', $Svg, '--out', $OutputDirectory, '--sizes', $Sizes)
if ($exitCode -ne 0) {
	throw "IconGenerator завершился с кодом $exitCode."
}

# Проверяем, что набор получился целиком: молча недописанный PNG или ICO
# превращается в пустой значок в exe и в пакете.
$stem = [IO.Path]::GetFileNameWithoutExtension($Svg)
foreach ($size in $Sizes.Split(',')) {
	$trimmed = $size.Trim()
	$png = Join-Path $OutputDirectory "$stem-$trimmed.png"
	if (-not (Test-Path -LiteralPath $png) -or (Get-Item -LiteralPath $png).Length -eq 0) {
		throw "Не создан PNG '$png'."
	}
}

$ico = Join-Path $OutputDirectory "$stem.ico"
if (-not (Test-Path -LiteralPath $ico) -or (Get-Item -LiteralPath $ico).Length -eq 0) {
	throw "Не создан ICO '$ico'."
}

Write-Host ''
Write-Host "Готово: $ico" -ForegroundColor Green
Write-Host 'Пересоберите RedComplexLauncher, чтобы значок попал в exe:'
Write-Host "  cmake --build '$build' --target RedComplexLauncher"
