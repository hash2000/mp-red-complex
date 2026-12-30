#Requires -Version 5.1
<#
.SYNOPSIS
	Собирает релизный пакет RedComplex: Release-сборку RedComplexLauncher и zip-архив.

.DESCRIPTION
	Один запуск выполняет весь путь выпуска версии на локальной машине:

	  1. подготавливает окружение Visual Studio и компилятор clang-cl;
	  2. конфигурирует каталог сборки в конфигурации Release (Ninja + vcpkg);
	  3. собирает цель RedComplexLauncher;
	  4. упаковывает переносимый архив скриптом package-release.ps1.

	Релиз собирается локально, а не на GitHub Actions: сборка Qt через vcpkg
	занимает больше диска, чем даёт стандартный раннер. Готовый zip
	прикладывается к GitHub Release вручную.

	Повторный запуск переиспользует каталог сборки: vcpkg берёт уже собранные
	зависимости, а CMake пересобирает только изменившиеся файлы.

.PARAMETER Version
	Версия для имени архива, например 0.1.0 или 0.2.0-beta. Ведущая «v»
	отбрасывается. По умолчанию берётся из git: если текущий коммит помечен
	тегом vX.Y.Z, используется версия тега, иначе 0.0.0-local.

.PARAMETER BuildDirectory
	Каталог релизной сборки. По умолчанию — build\x64-Clang-Release; штатный
	Debug-каталог build\x64-Clang-Debug не переиспользуется, чтобы не менять его
	конфигурацию. Относительный путь считается от корня репозитория.

.PARAMETER Triplet
	Триплет vcpkg. По умолчанию x64-windows: в нём уже установлены и Debug-, и
	Release-библиотеки, поэтому Qt не пересобирается. Значение
	x64-windows-release даёт пакет только из Release-библиотек, но требует
	установки всех портов заново — это долго.

.PARAMETER OutputDirectory
	Каталог для готового архива. По умолчанию — artifacts в корне репозитория.

.PARAMETER VcpkgRoot
	Каталог клона vcpkg. По умолчанию определяется по VCPKG_ROOT,
	VCPKG_INSTALLATION_ROOT, CMAKE_TOOLCHAIN_FILE или CMakeSettings.json.

.PARAMETER ClangClPath
	Путь к clang-cl.exe. По умолчанию ищется в Visual Studio, затем в PATH и в
	отдельной установке LLVM; если не найден, сборка идёт компилятором MSVC.

.PARAMETER Clean
	Удалить каталог сборки перед конфигурацией: полная пересборка с нуля.
	Зависимости vcpkg берутся из локального кэша пакетов.

.PARAMETER Reconfigure
	Заново выполнить конфигурацию CMake, даже если каталог уже настроен.

.PARAMETER NoPackage
	Только собрать RedComplexLauncher, не упаковывать архив.

.PARAMETER RunTests
	Собрать и прогнать тесты (цель run_tests) перед упаковкой.

.PARAMETER NoVerify
	Не проверять через dumpbin, что все внешние DLL попали в архив.

.PARAMETER KeepStaging
	Не удалять промежуточный каталог развёртывания: удобно проверить пакет.

.PARAMETER NoQtDeploy
	Не вызывать windeployqt: библиотеки и плагины Qt копируются из vcpkg вручную.

.PARAMETER Parallel
	Число параллельных задач сборки. По умолчанию — все доступные ядра.

.PARAMETER NoVsEnvironment
	Не инициализировать окружение Visual Studio, если оно уже настроено.

.EXAMPLE
	.\scripts\build-release.ps1

	Собирает архив версии 0.0.0-local (или тега текущего коммита) в artifacts.

.EXAMPLE
	.\scripts\build-release.ps1 -Version 0.2.0 -RunTests -KeepStaging

	Собирает версию 0.2.0, прогоняет тесты и оставляет каталог развёртывания
	для проверки.

.EXAMPLE
	.\scripts\build-release.ps1 -Clean -Version 0.2.0

	Полная пересборка с нуля: зависимости vcpkg ставятся заново.
#>
[CmdletBinding()]
param(
	[string]$Version,

	[string]$BuildDirectory = 'build\x64-Clang-Release',

	[string]$Triplet = 'x64-windows',

	[string]$OutputDirectory = 'artifacts',

	[string]$VcpkgRoot,

	[string]$ClangClPath,

	[switch]$Clean,

	[switch]$Reconfigure,

	[switch]$NoPackage,

	[switch]$RunTests,

	[switch]$NoVerify,

	[switch]$KeepStaging,

	[switch]$NoQtDeploy,

	[int]$Parallel = 0,

	[switch]$NoVsEnvironment
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot '_common.ps1')

$root = Get-RedComplexRepositoryRoot

# --- Параметры сборки -------------------------------------------------------

if (-not $Version) {
	$Version = Get-RedComplexReleaseVersion
}

if (-not [IO.Path]::IsPathRooted($BuildDirectory)) {
	$BuildDirectory = Join-Path $root $BuildDirectory
}
$build = Assert-RedComplexSafeBuildDirectory -Path $BuildDirectory

if (-not [IO.Path]::IsPathRooted($OutputDirectory)) {
	$OutputDirectory = Join-Path $root $OutputDirectory
}

# --- Инструменты ------------------------------------------------------------

# Toolchain определяется до инициализации окружения Visual Studio: VsDevCmd
# подставляет собственный клон vcpkg (VCPKG_ROOT), а проект собирается с
# зависимостями из своего клона и зафиксированным builtin-baseline.
$toolchain = Resolve-RedComplexVcpkgToolchain -VcpkgRoot $VcpkgRoot

if (-not $NoVsEnvironment) {
	# clang-cl берёт системные заголовки и библиотеки из окружения Visual Studio.
	Initialize-RedComplexVsEnvironment
}

Assert-RedComplexCommand -Name 'cmake' -Hint 'Установите CMake 4.1+ и добавьте его в PATH.'
Assert-RedComplexCommand -Name 'ninja' -Hint 'Установите Ninja и добавьте его в PATH.'

$clangCl = $null
if ($ClangClPath) {
	if (-not (Test-Path -LiteralPath $ClangClPath)) {
		throw "Не найден clang-cl по указанному пути: $ClangClPath"
	}
	$clangCl = (Resolve-Path -LiteralPath $ClangClPath).Path
}
else {
	$clangCl = Find-RedComplexClangCl
}
if (-not $clangCl) {
	Write-Warning 'clang-cl не найден: сборка пойдёт компилятором Visual Studio (MSVC).'
}

# --- Конфигурация CMake -----------------------------------------------------

if ($Clean) {
	if (Test-Path -LiteralPath $build) {
		Write-Host "Удаление каталога сборки: $build" -ForegroundColor Yellow
		Remove-Item -LiteralPath $build -Recurse -Force
	}
}

if (-not (Test-Path -LiteralPath $build)) {
	New-Item -ItemType Directory -Path $build -Force | Out-Null
}
$build = (Resolve-Path -LiteralPath $build).Path

$configureArguments = @(
	'-S', $root,
	'-B', $build,
	'-G', 'Ninja',
	'-DCMAKE_BUILD_TYPE=Release',
	"-DVCPKG_TARGET_TRIPLET=$Triplet",
	"-DCMAKE_TOOLCHAIN_FILE=$toolchain"
)
if ($clangCl) {
	$configureArguments += "-DCMAKE_CXX_COMPILER=$clangCl"
}

$cache = Join-Path $build 'CMakeCache.txt'
$needsConfigure = $true
if ((Test-Path -LiteralPath $cache) -and -not $Reconfigure) {
	$cachedBuildType = Get-RedComplexCMakeCacheValue -BuildDirectory $build -Name 'CMAKE_BUILD_TYPE'
	$cachedTriplet = Get-RedComplexCMakeCacheValue -BuildDirectory $build -Name 'VCPKG_TARGET_TRIPLET'
	$cachedCompiler = Get-RedComplexCMakeCacheValue -BuildDirectory $build -Name 'CMAKE_CXX_COMPILER'
	$sameCompiler = $true
	if ($clangCl) {
		$sameCompiler = $cachedCompiler -and
			(([IO.Path]::GetFullPath($cachedCompiler)).TrimEnd('\') -ieq ([IO.Path]::GetFullPath($clangCl)).TrimEnd('\'))
	}
	if ($cachedBuildType -eq 'Release' -and $cachedTriplet -eq $Triplet -and $sameCompiler) {
		$needsConfigure = $false
	}
}

if ($needsConfigure) {
	# При смене компилятора или триплета старый кэш недействителен, и CMake
	# отказывается переконфигурировать каталог: убираем его, как это делает
	# build\reconfigure-build.ps1.
	if (Test-Path -LiteralPath $cache) {
		Write-Host 'Параметры сборки изменились: CMakeCache.txt будет создан заново.' -ForegroundColor Yellow
		Remove-Item -LiteralPath $cache -Force
	}

	Write-Host "Конфигурация: Release, $Triplet" -ForegroundColor Cyan
	Write-Host "  каталог сборки: $build"
	Write-Host "  toolchain vcpkg: $toolchain"
	if ($clangCl) {
		Write-Host "  компилятор: $clangCl"
	}
	else {
		Write-Host '  компилятор: MSVC (clang-cl не найден)'
	}

	$exitCode = Invoke-RedComplexNativeCommand -FilePath 'cmake' -Arguments $configureArguments
	if ($exitCode -ne 0) {
		throw "Конфигурация CMake завершилась с кодом $exitCode."
	}
}
else {
	Write-Host "Каталог сборки уже сконфигурирован: $build" -ForegroundColor Cyan
}

# --- Сборка -----------------------------------------------------------------

$buildArguments = @('--build', $build, '--target', 'RedComplexLauncher')
if ($Parallel -gt 0) {
	$buildArguments += @('--parallel', $Parallel)
}
else {
	$buildArguments += '--parallel'
}

Write-Host 'Сборка: RedComplexLauncher (Release)' -ForegroundColor Cyan
$exitCode = Invoke-RedComplexNativeCommand -FilePath 'cmake' -Arguments $buildArguments
if ($exitCode -ne 0) {
	throw "Сборка RedComplexLauncher завершилась с кодом $exitCode."
}

$exePath = Join-Path $build 'RedComplexLauncher.exe'
if (-not (Test-Path -LiteralPath $exePath)) {
	throw "После сборки не найден '$exePath'."
}

if ($RunTests) {
	Initialize-RedComplexTestEnvironment -BuildDirectory $build

	$testArguments = @('--build', $build, '--target', 'run_tests')
	if ($Parallel -gt 0) {
		$testArguments += @('--parallel', $Parallel)
	}
	else {
		$testArguments += '--parallel'
	}

	Write-Host 'Тесты: run_tests' -ForegroundColor Cyan
	$exitCode = Invoke-RedComplexNativeCommand -FilePath 'cmake' -Arguments $testArguments
	if ($exitCode -ne 0) {
		throw "Тесты завершились с кодом ${exitCode}: релизный пакет не собирается из непроверенной сборки."
	}
}

# --- Упаковка ---------------------------------------------------------------

if ($NoPackage) {
	Write-Host "Готово: RedComplexLauncher.exe собран в '$build' (упаковка отключена)." -ForegroundColor Green
	return
}

$packageScript = Join-Path $PSScriptRoot 'package-release.ps1'
if (-not (Test-Path -LiteralPath $packageScript)) {
	throw "Не найден скрипт упаковки: $packageScript"
}

$packageArguments = @{
	Version         = $Version
	BuildDirectory  = $build
	OutputDirectory = $OutputDirectory
}
if (-not $NoVerify) {
	$packageArguments['VerifyDependencies'] = $true
}
if ($KeepStaging) {
	$packageArguments['KeepStaging'] = $true
}
if ($NoQtDeploy) {
	$packageArguments['NoQtDeploy'] = $true
}

& $packageScript @packageArguments

$packageVersion = $Version.Trim()
if ($packageVersion.StartsWith('v') -or $packageVersion.StartsWith('V')) {
	$packageVersion = $packageVersion.Substring(1)
}
$archivePath = Join-Path $OutputDirectory "RedComplex-$packageVersion-win64.zip"

if (-not (Test-Path -LiteralPath $archivePath)) {
	throw "Упаковка завершилась, но архив не найден: $archivePath"
}

$sizeMb = [math]::Round((Get-Item -LiteralPath $archivePath).Length / 1MB, 1)
Write-Host ''
Write-Host "Релизный пакет готов: $archivePath ($sizeMb МБ)" -ForegroundColor Green
Write-Host 'Осталось приложить его к GitHub Release (см. docs\releases\README.md).'
