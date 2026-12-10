#Requires -Version 5.1
<#
.SYNOPSIS
	Проверяет полный путь отчёта о падении: команда diag action=crash-test в CI.

.DESCRIPTION
	Запускает Launcher с командой `diag action=crash-test`, дожидается завершения
	и проверяет весь диагностический пайплайн:

	  - код завершения процесса (0xC0000005);
	  - JSON-отчёт: тип, код исключения, pid, наличие дампа;
	  - minidump: сигнатура MDMP, каталог потоков, ExceptionStream, ModuleListStream
	    и наличие Launcher.exe в списке модулей;
	  - журнал приложения.

	Запуск изолирован: временный рабочий каталог с копией Configurations и
	профиль через REDCOMPLEX_PROFILE_DIR, поэтому профиль пользователя не
	затрагивается. Отчёт, дамп и журнал копируются в <build>\crash-test-artifacts.

.EXAMPLE
	.\scripts\run-crash-test.ps1

.EXAMPLE
	.\scripts\run-crash-test.ps1 -BuildDirectory build\x64-Clang-Release -KeepArtifacts

.EXAMPLE
	.\scripts\run-crash-test.ps1 -Platform offscreen
#>
[CmdletBinding()]
param(
	[string]$BuildDirectory,
	[int]$TimeoutSeconds = 180,
	[string]$Platform,
	[switch]$KeepArtifacts,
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

$root = Get-RedComplexRepositoryRoot
$build = Resolve-RedComplexBuildDirectory -BuildDirectory $BuildDirectory

$launcher = Join-Path $build 'Launcher.exe'
if (-not (Test-Path -LiteralPath $launcher)) {
	$found = Get-ChildItem -LiteralPath $build -Filter 'Launcher.exe' -Recurse -File -ErrorAction SilentlyContinue |
		Select-Object -First 1
	if (-not $found) {
		throw "Не найден Launcher.exe в '$build'. Соберите цель Launcher."
	}
	$launcher = $found.FullName
}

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

$workDirectory = Join-Path ([IO.Path]::GetTempPath()) ('redcomplex-crash-test-' + [guid]::NewGuid().ToString('N'))
$profileDirectory = Join-Path $workDirectory 'profile'
$artifactsDirectory = Join-Path $build 'crash-test-artifacts'
$previousProfileOverride = $env:REDCOMPLEX_PROFILE_DIR
$keepWorkDirectory = $false

try {
	Write-CrashTestStep 'Изолированный профиль и рабочая копия Configurations'
	# Профиль — рабочая копия эталонной конфигурации: заполняем её заранее,
	# иначе первый запуск не найдёт bootstrap.yaml (его готовит обновление
	# конфигурации, которое показывает модальный диалог и в CI не подходит).
	New-Item -ItemType Directory -Path $profileDirectory -Force | Out-Null
	Copy-Item -Path (Join-Path $root 'src\Configurations\*') -Destination $profileDirectory -Recurse -Force
	Copy-Item -LiteralPath (Join-Path $root 'src\Configurations') -Destination $workDirectory -Recurse -Force
	$env:REDCOMPLEX_PROFILE_DIR = $profileDirectory

	$stdoutPath = Join-Path $workDirectory 'stdout.log'
	$stderrPath = Join-Path $workDirectory 'stderr.log'

	Write-CrashTestStep 'Запуск Launcher с --command "diag action=crash-test"'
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

	# Потоки читаются асинхронно: заполненный буфер канала иначе блокирует процесс.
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
	$expectedExitCode = -1073741819   # 0xC0000005 в виде знакового Int32
	Assert-CrashTestCondition -Condition ($exitCode -eq $expectedExitCode) `
		-Message ("Ожидался код завершения 0xC0000005 ({0}), получен {1}. stderr: {2}" -f $expectedExitCode, $exitCode, $stderrPath)

	Write-CrashTestStep 'Проверка JSON-отчёта'
	$crashesDirectory = Join-Path $profileDirectory 'crashes'
	Assert-CrashTestCondition -Condition (Test-Path -LiteralPath $crashesDirectory) `
		-Message ("Каталог отчётов не создан: {0}" -f $crashesDirectory)

	$reportFile = Get-ChildItem -LiteralPath $crashesDirectory -Filter 'report-*.json' -File |
		Sort-Object LastWriteTime -Descending | Select-Object -First 1
	Assert-CrashTestCondition -Condition ($null -ne $reportFile) `
		-Message ("Отчёт о падении не появился в {0}" -f $crashesDirectory)

	$report = Get-Content -LiteralPath $reportFile.FullName -Raw | ConvertFrom-Json
	Assert-CrashTestCondition -Condition ($report.kind -eq 'unhandled-exception') `
		-Message ("Тип отчёта '{0}', ожидался unhandled-exception." -f $report.kind)
	Assert-CrashTestCondition -Condition (([int64]$report.exceptionCode) -eq 3221225477) `
		-Message ("Код исключения {0}, ожидался 3221225477 (0xC0000005)." -f $report.exceptionCode)
	Assert-CrashTestCondition -Condition ($report.hasDump -eq $true) `
		-Message 'Обработчик не записал дамп: hasDump = false.'
	Assert-CrashTestCondition -Condition ($report.summary -like '*0xC0000005*') `
		-Message ("В описании сбоя нет кода 0xC0000005: {0}" -f $report.summary)
	Assert-CrashTestCondition -Condition ([int64]$report.pid -eq [int64]$process.Id) `
		-Message ("Отчёт принадлежит процессу {0}, ожидался {1}." -f $report.pid, $process.Id)
	Assert-CrashTestCondition -Condition ([int64]$report.timestampMs -ge $startedAtMs) `
		-Message 'Найден отчёт предыдущего запуска: время старше начала проверки.'

	Write-CrashTestStep 'Проверка minidump'
	$dumpPath = Join-Path $crashesDirectory ($reportFile.BaseName + '.dmp')
	Assert-CrashTestCondition -Condition (Test-Path -LiteralPath $dumpPath) `
		-Message ("Дамп не найден: {0}" -f $dumpPath)

	$dumpInfo = Get-Item -LiteralPath $dumpPath
	Assert-CrashTestCondition -Condition ($dumpInfo.Length -gt 64KB) `
		-Message ("Дамп слишком мал: {0} байт." -f $dumpInfo.Length)

	$bytes = [IO.File]::ReadAllBytes($dumpPath)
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
			$hasExceptionStream = $true   # ExceptionStream
		}
		if ($streamType -eq 4) {
			$hasModuleList = $true        # ModuleListStream
		}

		$index++
	}

	Assert-CrashTestCondition -Condition $hasExceptionStream `
		-Message 'В дампе нет потока исключения (ExceptionStream): потерян контекст падения.'
	Assert-CrashTestCondition -Condition $hasModuleList `
		-Message 'В дампе нет списка модулей (ModuleListStream).'

	$dumpText = [Text.Encoding]::Unicode.GetString($bytes)
	Assert-CrashTestCondition -Condition ($dumpText.Contains('Launcher.exe')) `
		-Message 'В дампе нет модуля Launcher.exe: список модулей пуст или повреждён.'

	Write-CrashTestStep 'Проверка журнала'
	$logsDirectory = Join-Path $profileDirectory 'logs'
	$logFile = Get-ChildItem -LiteralPath $logsDirectory -Filter '*.log' -File -ErrorAction SilentlyContinue |
		Sort-Object LastWriteTime -Descending | Select-Object -First 1
	Assert-CrashTestCondition -Condition ($null -ne $logFile) `
		-Message ("Журнал не создан в {0}" -f $logsDirectory)
	Assert-CrashTestCondition -Condition ($logFile.Length -gt 0) `
		-Message 'Журнал пуст.'

	$fullBuild = [IO.Path]::GetFullPath($build).TrimEnd('\', '/')
	$fullArtifacts = [IO.Path]::GetFullPath($artifactsDirectory)
	Assert-CrashTestCondition -Condition ($fullArtifacts.StartsWith($fullBuild + '\', [StringComparison]::OrdinalIgnoreCase)) `
		-Message ("Каталог артефактов вне каталога сборки: {0}" -f $fullArtifacts)

	if (Test-Path -LiteralPath $artifactsDirectory) {
		Remove-Item -LiteralPath $artifactsDirectory -Recurse -Force
	}
	New-Item -ItemType Directory -Path $artifactsDirectory -Force | Out-Null
	Copy-Item -LiteralPath $reportFile.FullName -Destination $artifactsDirectory
	Copy-Item -LiteralPath $dumpPath -Destination $artifactsDirectory
	Copy-Item -LiteralPath $logsDirectory -Destination (Join-Path $artifactsDirectory 'logs') -Recurse

	Write-Host ''
	Write-Host 'Проверка отчёта о падении пройдена.' -ForegroundColor Green
	Write-Host ("  процесс:   {0} (код 0xC0000005)" -f $process.Id)
	Write-Host ("  отчёт:     {0}" -f $reportFile.FullName)
	Write-Host ("  дамп:      {0} ({1:N0} байт)" -f $dumpPath, $dumpInfo.Length)
	Write-Host ("  артефакты: {0}" -f $artifactsDirectory)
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
