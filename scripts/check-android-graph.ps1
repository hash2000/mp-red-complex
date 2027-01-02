#Requires -Version 5.1
<#
.SYNOPSIS
	Проверяет транзитивный граф зависимостей CMake цели мобильного чата.

.DESCRIPTION
	Генерирует граф CMake через --graphviz для уже сконфигурированного каталога
	сборки (сборка исходников не запускается) и обходит все достижимые цели от
	-Target. Завершается с кодом 1, если в транзитивном замыкании найдены
	desktop-only цели, GNS или OpenGL виджеты.

.EXAMPLE
	powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\check-android-graph.ps1 -BuildDirectory build\x64-Clang-Debug
#>
[CmdletBinding()]
param(
	[string]$BuildDirectory = 'build\x64-Clang-Debug',
	[string]$Target = 'RedComplexChatAndroid',
	[switch]$AllowGns,
	[string[]]$ExtraForbidden = @()
)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$buildPath = $BuildDirectory
if (-not [IO.Path]::IsPathRooted($buildPath)) {
	$buildPath = Join-Path $root $buildPath
}
if (-not (Test-Path -LiteralPath (Join-Path $buildPath 'CMakeCache.txt'))) {
	throw "Каталог '$buildPath' не содержит CMakeCache.txt. Сначала сконфигурируйте CMake."
}

$forbiddenExact = @(
	'RedComplexGraphics',
	'RedComplexBoard',
	'RedComplexInteraction',
	'RedComplexDocumentsUI',
	'RedComplexCollabModule',
	'RedComplexUsersModule',
	'RedComplexDatabaseModule',
	'RedComplexEngine',
	'RedComplexConsoleModule',
	'RedComplexLauncher',
	'RedComplexCrashHandler',
	'Qt6::OpenGL',
	'Qt6::OpenGLWidgets',
	'Qt6OpenGL',
	'Qt6OpenGLWidgets'
)
if (-not $AllowGns) {
	$forbiddenExact += @('GameNetworkingSockets', 'GameNetworkingSockets::GameNetworkingSockets')
}
$forbiddenExact = $forbiddenExact + $ExtraForbidden

$tempDir = Join-Path ([IO.Path]::GetTempPath()) ('rc-graph-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $tempDir | Out-Null
$dotFile = Join-Path $tempDir 'graph.dot'

try {
	& cmake --graphviz="$dotFile" "$buildPath" | Out-Null
	if ($LASTEXITCODE -ne 0) {
		throw "cmake --graphviz завершился с кодом $LASTEXITCODE для '$buildPath'."
	}
	if (-not (Test-Path -LiteralPath $dotFile)) {
		throw "Файл графа '$dotFile' не создан."
	}

	$nodes = @{}
	$edges = New-Object 'System.Collections.Generic.List[object]'
	foreach ($line in Get-Content -LiteralPath $dotFile) {
		if ($line -match '^\s*"(?<id>[^"]+)"\s*\[(?<attrs>.*)\]\s*;?\s*$') {
			$nodeId = $Matches['id']
			$attrs = $Matches['attrs']
			if ($attrs -match 'label\s*=\s*"(?<label>(?:[^"\\]|\\.)*)"') {
				$rawLabel = $Matches['label']
				$sep = $rawLabel.IndexOf('\n')
				$firstLine = if ($sep -ge 0) { $rawLabel.Substring(0, $sep) } else { $rawLabel }
				$nodes[$nodeId] = $firstLine.Trim()
			}
		}
		elseif ($line -match '^\s*"(?<from>[^"]+)"\s*->\s*"(?<to>[^"]+)"') {
			$edges.Add([pscustomobject]@{ From = $Matches['from']; To = $Matches['to'] })
		}
	}

	$startIds = @($nodes.GetEnumerator() | Where-Object { $_.Value -eq $Target } | ForEach-Object { $_.Key })
	if ($startIds.Count -eq 0) {
		throw "Цель '$Target' не найдена среди узлов графа '$dotFile'. Проверьте -Target и конфигурацию сборки."
	}

	$adjacency = @{}
	foreach ($edge in $edges) {
		if (-not $adjacency.ContainsKey($edge.From)) {
			$adjacency[$edge.From] = New-Object 'System.Collections.Generic.List[string]'
		}
		$adjacency[$edge.From].Add($edge.To)
	}

	$visited = New-Object 'System.Collections.Generic.HashSet[string]'
	$queue = New-Object 'System.Collections.Generic.Queue[string]'
	foreach ($id in $startIds) {
		if ($visited.Add($id)) {
			$queue.Enqueue($id)
		}
	}
	while ($queue.Count -gt 0) {
		$current = $queue.Dequeue()
		if ($adjacency.ContainsKey($current)) {
			foreach ($next in $adjacency[$current]) {
				if ($visited.Add($next)) {
					$queue.Enqueue($next)
				}
			}
		}
	}

	$reachableNames = @($visited | ForEach-Object { $nodes[$_] } | Sort-Object -Unique)
	$violations = New-Object 'System.Collections.Generic.List[string]'
	foreach ($name in $reachableNames) {
		if ($forbiddenExact -contains $name) {
			$violations.Add($name)
			continue
		}
		$lower = $name.ToLowerInvariant()
		$gnsForbidden = (-not $AllowGns) -and ($lower.Contains('gnspeer') -or
			$lower.Contains('gamenetworkingsockets') -or $lower.Contains('/gns/') -or $lower -eq 'gns')
		if ($gnsForbidden -or $lower.Contains('opengl')) {
			$violations.Add($name)
		}
	}

	if ($violations.Count -gt 0) {
		Write-Host "Граф цели '$Target' содержит запрещённые транзитивные зависимости:" -ForegroundColor Red
		$violations | Sort-Object -Unique | ForEach-Object { Write-Host "  - $_" -ForegroundColor Red }
		exit 1
	}

	Write-Host ("Граф цели '{0}' чист: проверено достижимых узлов {1} (уникальных имён {2}); desktop-only цели, GNS и OpenGL отсутствуют." -f $Target, $visited.Count, $reachableNames.Count) -ForegroundColor Green
	exit 0
}
finally {
	Remove-Item -LiteralPath $tempDir -Recurse -Force -ErrorAction SilentlyContinue
}
