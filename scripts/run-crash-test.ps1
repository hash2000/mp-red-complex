#Requires -Version 5.1
<#
.SYNOPSIS
	Проверяет весь путь отчёта о падении: SEH, fast-fail и переполнение стека.

.DESCRIPTION
	Сценарий 1 — приложение: RedComplexLauncher запускается с `diag action=crash-test`,
	падение обрабатывает внешний обработчик (RedComplexCrashHandler.exe).

	Сценарии 2 и 3 — fast-fail и переполнение стека: их не ловит SEH-фильтр,
	их обрабатывает тот же внешний обработчик через отладочный цикл.
	Запускается вспомогательный процесс TestCrashHelper.exe с нужным режимом.

	Для каждого сценария проверяются: код завершения, JSON-отчёт (тип, код
	исключения, наличие дампа) и сам minidump (сигнатура MDMP, каталог потоков,
	ExceptionStream, список модулей). Запуск изолирован: рабочий каталог с
	копией Configurations и профиль через REDCOMPLEX_PROFILE_DIR; профиль
	пользователя не затрагивается. Отчёты и дампы копируются в
	<build>\crash-test-artifacts\<сценарий>.

.EXAMPLE
	.\scripts\run-crash-test.ps1

.EXAMPLE
	.\scripts\run-crash-test.ps1 -BuildDirectory build\x64-Clang-Release -Platform offscreen

.EXAMPLE
	.\scripts\run-crash-test.ps1 -NoHelperScenarios -KeepArtifacts
#>
[CmdletBinding()]
param(
	[string]$BuildDirectory,
	[int]$TimeoutSeconds = 180,
	[string]$Platform,
	[switch]$KeepArtifacts,
	[switch]$NoHelperScenarios,
	[switch]$NoVsEnvironment
)

. (Join-Path $PSScriptRoot '_common.ps1')

function Write-CrashTestStep {
	param(
		[Parameter(Mandatory = $true)]
		[string]$Message
	)

	Write-Host ('==> ' + $Message) -ForegroundColor Cyan
}

function Assert-CrashTestCondition {
	param(
		[Parameter(Mandatory = $true)]
		[bool]$Condition,

		[Parameter(Mandatory = $true)]
		[string]$Message
	)

	if (-not $Condition) {
		throw $Message
	}
}

function Get-LatestCrashReport {
	param(
		[Parameter(Mandatory = $true)]
		[string]$Directory
	)

	$report = Get-ChildItem -LiteralPath $Directory -Filter 'report-*.json' -File -ErrorAction SilentlyContinue |
		Sort-Object LastWriteTime -Descending | Select-Object -First 1
	if (-not $report) {
		$report = Get-ChildItem -LiteralPath $Directory -Filter 'wer-*.json' -File -ErrorAction SilentlyContinue |
			Sort-Object LastWriteTime -Descending | Select-Object -First 1
	}

	return $report
}

function Assert-Minidump {
	param(
		[Parameter(Mandatory = $true)]
		[string]$Path,

		[Parameter(Mandatory = $true)]
		[string]$ModuleName
	)

	Assert-CrashTestCondition -Condition (Test-Path -LiteralPath $Path) `
		-Message ("Дамп не найден: {0}" -f $Path)

	$dumpInfo = Get-Item -LiteralPath $Path
	Assert-CrashTestCondition -Condition ($dumpInfo.Length -gt 64KB) `
		-Message ("Дамп слишком мал: {0} байт." -f $dumpInfo.Length)

	$bytes = [IO.File]::ReadAllBytes($Path)
	Assert-CrashTestCondition -Condition ($bytes.Length -ge 32) `
		-Message 'Дамп короче заголовка MINIDUMP.'
	Assert-CrashTestCondition -Condition ($bytes[0] -eq 0x4D -and $bytes[1] -eq 0x44 -and $bytes[2] -eq 0x4D -and $bytes[3] -eq 0x50) `
		-Message 'Дамп не начинается с сигнатуры MDMP.'

	$streamCount = [BitConverter]::ToUInt32($bytes, 8)
	$directoryRva = [BitConverter]::ToUInt32($bytes, 12)
	Assert-CrashTestCondition -Condition ($streamCount -gt 0) `
		-Message 'В дампе нет потоков.'
	Assert-CrashTestCondition -Condition (([int64]$directoryRva + 12 * [int64]$streamCount) -le $bytes.Length) `
		-Message 'Каталог потоков дампа выходит за пределы файла.'

	$hasExceptionStream = $false
	$hasModuleList = $false
	$index = 0
	while ($index -lt $streamCount) {
		$entryOffset = [int64]$directoryRva + 12 * $index
		if (($entryOffset + 12) -gt $bytes.Length) {
			break
		}

		$streamType = [BitConverter]::ToUInt32($bytes, $entryOffset)
		if ($streamType -eq 6) {
			$hasExceptionStream = $true
		}
		if ($streamType -eq 4) {
			$hasModuleList = $true
		}

		$index++
	}

	Assert-CrashTestCondition -Condition $hasExceptionStream `
		-Message 'В дампе нет потока исключения (ExceptionStream): потерян контекст падения.'
	Assert-CrashTestCondition -Condition $hasModuleList `
		-Message 'В дампе нет списка модулей (ModuleListStream).'

	$dumpText = [Text.Encoding]::Unicode.GetString($bytes)
	Assert-CrashTestCondition -Condition ($dumpText.Contains($ModuleName)) `
		-Message ("В дампе нет модуля {0}." -f $ModuleName)

	return $dumpInfo
}

function Assert-CrashReport {
	param(
		[Parameter(Mandatory = $true)]
		[string]$Path,

		[Parameter(Mandatory = $true)]
		[string]$Kind,

		[Parameter(Mandatory = $true)]
		[long]$ExceptionCode,

		[long]$ProcessId = 0
	)

	$report = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json

	Assert-CrashTestCondition -Condition ($report.kind -eq $Kind) `
		-Message ("Тип отчёта '{0}', ожидался {1}." -f $report.kind, $Kind)
	Assert-CrashTestCondition -Condition (([int64]$report.exceptionCode) -eq $ExceptionCode) `
		-Message ("Код исключения {0}, ожидался {1}." -f $report.exceptionCode, $ExceptionCode)
	Assert-CrashTestCondition -Condition ($report.hasDump -eq $true) `
		-Message 'Обработчик не записал дамп: hasDump = false.'
	Assert-CrashTestCondition -Condition ($report.summary -match ('0x{0:X8}' -f $ExceptionCode)) `
		-Message ("В описании сбоя нет кода 0x{0:X8}: {1}" -f $ExceptionCode, $report.summary)
	Assert-CrashTestCondition -Condition ([int64]$report.pid -gt 0) `
		-Message 'В отчёте нет pid процесса.'

	if ($ProcessId -gt 0) {
		Assert-CrashTestCondition -Condition ([int64]$report.pid -eq [int64]$ProcessId) `
			-Message ("Отчёт принадлежит процессу {0}, ожидался {1}." -f $report.pid, $ProcessId)
	}

	return $report
}

function Copy-CrashTestArtifacts {
	param(
		[Parameter(Mandatory = $true)]
		[string]$Directory,

		[Parameter(Mandatory = $true)]
		[string]$ReportPath,

		[Parameter(Mandatory = $true)]
		[string]$DumpPath
	)

	New-Item -ItemType Directory -Path $Directory -Force | Out-Null
	Copy-Item -LiteralPath $ReportPath -Destination $Directory
	Copy-Item -LiteralPath $DumpPath -Destination $Directory
}

$root = Get-RedComplexRepositoryRoot
$build = Resolve-RedComplexBuildDirectory -BuildDirectory $BuildDirectory

$launcher = Join-Path $build 'RedComplexLauncher.exe'
if (-not (Test-Path -LiteralPath $launcher)) {
	$found = Get-ChildItem -LiteralPath $build -Filter 'RedComplexLauncher.exe' -Recurse -File -ErrorAction SilentlyContinue |
		Select-Object -First 1
	if (-not $found) {
		throw "Не найден RedComplexLauncher.exe в '$build'. Соберите цель RedComplexLauncher."
	}
	$launcher = $found.FullName
}

$crashHandler = Join-Path (Split-Path -Parent $launcher) 'RedComplexCrashHandler.exe'
if (-not (Test-Path -LiteralPath $crashHandler)) {
	throw "Не найден RedComplexCrashHandler.exe рядом с RedComplexLauncher.exe. Его собирает цель RedComplexLauncher."
}

$helper = Join-Path $build 'TestCrashHelper.exe'

# Qt и зависимости vcpkg: приложение запускается из каталога сборки.
$triplet = Get-RedComplexCMakeCacheValue -BuildDirectory $build -Name 'VCPKG_TARGET_TRIPLET'
if (-not $triplet) {
	$triplet = 'x64-windows'
}
foreach ($flavor in @('debug', 'release')) {
	$bin = Join-Path $build ("vcpkg_installed\$triplet\$flavor\bin")
	if (Test-Path -LiteralPath $bin) {
		$env:PATH = $bin + ';' + $env:PATH
	}
}
$env:PATH = (Split-Path -Parent $launcher) + ';' + $env:PATH

Initialize-RedComplexTestEnvironment -BuildDirectory $build -Platform $Platform

$fullBuild = [IO.Path]::GetFullPath($build).TrimEnd('\', '/')
$artifactsRoot = Join-Path $build 'crash-test-artifacts'
$fullArtifacts = [IO.Path]::GetFullPath($artifactsRoot)
if (-not $fullArtifacts.StartsWith($fullBuild + '\', [StringComparison]::OrdinalIgnoreCase)) {
	throw ("Каталог артефактов вне каталога сборки: {0}" -f $fullArtifacts)
}
if (Test-Path -LiteralPath $artifactsRoot) {
	Remove-Item -LiteralPath $artifactsRoot -Recurse -Force
}
New-Item -ItemType Directory -Path $artifactsRoot -Force | Out-Null

$workDirectory = Join-Path ([IO.Path]::GetTempPath()) ('redcomplex-crash-test-' + [guid]::NewGuid().ToString('N'))
$previousProfileOverride = $env:REDCOMPLEX_PROFILE_DIR
$keepWorkDirectory = $false
$scenarios = @()

try {
	# --- Сценарий 1: приложение, SEH через команду diag action=crash-test ------
	Write-CrashTestStep 'Сценарий 1: RedComplexLauncher + diag action=crash-test'

	$profileDirectory = Join-Path $workDirectory 'profile'
	New-Item -ItemType Directory -Path $profileDirectory -Force | Out-Null
	# Профиль — рабочая копия эталонной конфигурации: иначе первый запуск
	# требует обновления конфигурации с модальным диалогом.
	Copy-Item -Path (Join-Path $root 'src\Configurations\*') -Destination $profileDirectory -Recurse -Force
	Copy-Item -LiteralPath (Join-Path $root 'src\Configurations') -Destination $workDirectory -Recurse -Force
	$env:REDCOMPLEX_PROFILE_DIR = $profileDirectory

	$stdoutPath = Join-Path $workDirectory 'stdout.log'
	$stderrPath = Join-Path $workDirectory 'stderr.log'

	$startedAtMs = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
	$startInfo = New-Object System.Diagnostics.ProcessStartInfo
	$startInfo.FileName = $launcher
	$startInfo.Arguments = '--command="diag action=crash-test"'
	$startInfo.WorkingDirectory = $workDirectory
	$startInfo.UseShellExecute = $false
	$startInfo.RedirectStandardOutput = $true
	$startInfo.RedirectStandardError = $true
	$startInfo.CreateNoWindow = $true

	$process = New-Object System.Diagnostics.Process
	$process.StartInfo = $startInfo
	$null = $process.Start()

	$stdoutTask = $process.StandardOutput.ReadToEndAsync()
	$stderrTask = $process.StandardError.ReadToEndAsync()

	$exited = $process.WaitForExit($TimeoutSeconds * 1000)
	if (-not $exited) {
		try { $process.Kill() } catch { }
		try { $null = $process.WaitForExit(5000) } catch { }
	}

	$utf8 = New-Object System.Text.UTF8Encoding($false)
	[IO.File]::WriteAllText($stdoutPath, $stdoutTask.Result, $utf8)
	[IO.File]::WriteAllText($stderrPath, $stderrTask.Result, $utf8)

	if (-not $exited) {
		throw ("Приложение не завершилось за {0} с: команда не выполнилась или отчёт не записан." -f $TimeoutSeconds)
	}

	$exitCode = $process.ExitCode
	$expectedExitCode = -1073741819   # 0xC0000005
	Assert-CrashTestCondition -Condition ($exitCode -eq $expectedExitCode) `
		-Message ("Ожидался код завершения 0xC0000005 ({0}), получен {1}. stderr: {2}" -f $expectedExitCode, $exitCode, $stderrPath)

	$crashesDirectory = Join-Path $profileDirectory 'crashes'
	Assert-CrashTestCondition -Condition (Test-Path -LiteralPath $crashesDirectory) `
		-Message ("Каталог отчётов не создан: {0}" -f $crashesDirectory)

	$reportFile = Get-LatestCrashReport -Directory $crashesDirectory
	Assert-CrashTestCondition -Condition ($null -ne $reportFile) `
		-Message ("Отчёт о падении не появился в {0}" -f $crashesDirectory)

	$report = Assert-CrashReport -Path $reportFile.FullName -Kind 'unhandled-exception' `
		-ExceptionCode 3221225477 -ProcessId $process.Id

	Assert-CrashTestCondition -Condition ([int64]$report.timestampMs -ge $startedAtMs) `
		-Message 'Найден отчёт предыдущего запуска: время старше начала проверки.'

	$dumpPath = Join-Path $crashesDirectory ($reportFile.BaseName + '.dmp')
	$dumpInfo = Assert-Minidump -Path $dumpPath -ModuleName (Split-Path -Leaf $launcher)

	$logsDirectory = Join-Path $profileDirectory 'logs'
	$logFile = Get-ChildItem -LiteralPath $logsDirectory -Filter '*.log' -File -ErrorAction SilentlyContinue |
		Sort-Object LastWriteTime -Descending | Select-Object -First 1
	Assert-CrashTestCondition -Condition ($null -ne $logFile) `
		-Message ("Журнал не создан в {0}" -f $logsDirectory)
	Assert-CrashTestCondition -Condition ($logFile.Length -gt 0) -Message 'Журнал пуст.'

	Copy-CrashTestArtifacts -Directory (Join-Path $artifactsRoot 'seh') `
		-ReportPath $reportFile.FullName -DumpPath $dumpPath

	$scenarios += [pscustomobject]@{
		Name    = 'seh'
		Kind    = $report.kind
		Code    = ('0x{0:X8}' -f [long]$report.exceptionCode)
		Dump    = $dumpPath
		DumpSize = $dumpInfo.Length
	}

	# --- Сценарии 2 и 3: fast-fail и переполнение стека -----------------------
	if (-not $NoHelperScenarios) {
		if (-not (Test-Path -LiteralPath $helper)) {
			Write-Host ("Вспомогательный процесс не найден: {0}. Сценарии fast-fail и stack-overflow пропущены." -f $helper) -ForegroundColor Yellow
		}
		else {
			$helperScenarios = @(
				[pscustomobject]@{ Name = 'fast-fail'; Mode = 'fast-fail'; Kind = 'fast-fail'; Code = 3221227010 },
				[pscustomobject]@{ Name = 'stack-overflow'; Mode = 'stack-overflow'; Kind = 'stack-overflow'; Code = 3221225725 }
			)

			foreach ($scenario in $helperScenarios) {
				Write-CrashTestStep ('Сценарий: {0}' -f $scenario.Name)

				$directory = Join-Path $workDirectory ('helper-' + $scenario.Name)
				New-Item -ItemType Directory -Path $directory -Force | Out-Null

				$helperProcess = Start-Process -FilePath $helper `
					-ArgumentList ('"{0}" {1}' -f $directory, $scenario.Mode) `
					-WorkingDirectory $workDirectory `
					-PassThru

				$helperExited = $helperProcess.WaitForExit($TimeoutSeconds * 1000)
				if (-not $helperExited) {
					try { $helperProcess.Kill() } catch { }
					throw ("Сценарий {0}: процесс не завершился за {1} с." -f $scenario.Name, $TimeoutSeconds)
				}

				$helperReportFile = Get-LatestCrashReport -Directory $directory
				Assert-CrashTestCondition -Condition ($null -ne $helperReportFile) `
					-Message ("Сценарий {0}: отчёт не появился." -f $scenario.Name)

				$helperReport = Assert-CrashReport -Path $helperReportFile.FullName `
					-Kind $scenario.Kind -ExceptionCode $scenario.Code `
					-ProcessId $helperProcess.Id

				$helperDumpPath = Join-Path $directory ($helperReportFile.BaseName + '.dmp')
				$helperDump = Assert-Minidump -Path $helperDumpPath `
					-ModuleName (Split-Path -Leaf $helper)

				Copy-CrashTestArtifacts -Directory (Join-Path $artifactsRoot $scenario.Name) `
					-ReportPath $helperReportFile.FullName -DumpPath $helperDumpPath

				$scenarios += [pscustomobject]@{
					Name     = $scenario.Name
					Kind     = $helperReport.kind
					Code     = ('0x{0:X8}' -f [long]$helperReport.exceptionCode)
					Dump     = $helperDumpPath
					DumpSize = $helperDump.Length
				}
			}
		}
	}

	Write-Host ''
	Write-Host 'Проверка отчётов о падении пройдена.' -ForegroundColor Green
	foreach ($scenario in $scenarios) {
		Write-Host ("  {0,-16} {1,-20} {2} ({3:N0} байт)" -f $scenario.Name, $scenario.Kind, $scenario.Code, $scenario.DumpSize)
	}
	Write-Host ("  артефакты:      {0}" -f $artifactsRoot)
	Write-Host ''

	exit 0
}
catch {
	Write-Host ''
	Write-Host ('Проверка отчёта о падении не пройдена: ' + $_.Exception.Message) -ForegroundColor Red
	$keepWorkDirectory = $true
	if (Test-Path -LiteralPath $workDirectory) {
		Write-Host ("Рабочий каталог сохранён для разбора: {0}" -f $workDirectory) -ForegroundColor Yellow
	}
	exit 1
}
finally {
	if ($null -eq $previousProfileOverride) {
		Remove-Item Env:REDCOMPLEX_PROFILE_DIR -ErrorAction SilentlyContinue
	}
	else {
		$env:REDCOMPLEX_PROFILE_DIR = $previousProfileOverride
	}

	if (-not $keepWorkDirectory -and -not $KeepArtifacts -and (Test-Path -LiteralPath $workDirectory)) {
		Remove-Item -LiteralPath $workDirectory -Recurse -Force -ErrorAction SilentlyContinue
	}
}
