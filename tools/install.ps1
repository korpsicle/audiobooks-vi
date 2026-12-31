# Copies the mod into a game folder with VISE. A running game picks it up at once.
#   powershell -File tools/install.ps1 -Game <the folder with vise.ini> [-Lab station] [-Remove]
# -Lab puts in a test from spikes too; without it they're taken out. Files that didn't change are left alone, so nothing reloads for them.
# -Remove takes the plugin and script out again; plugins\audiobooks-vi (saved places, books) always stays.
param([Parameter(Mandatory = $true)][string]$Game, [ValidateSet('', 'station')][string]$Lab = '', [switch]$Remove)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
foreach ($d in 'plugins', 'scripts') { if (-not (Test-Path (Join-Path $Game $d))) { throw "$Game has no $d folder" } }

# Scripts reloading while the player is in Rafi's shop (Real Garages VI) breaks it and freezes them in place. Its log lines say
# whether they're in; a log from a game that's closed doesn't count.
$log = Join-Path $Game 'vise.log'
if ((Test-Path $log) -and (Get-Process -Name 'darner*', 'larp*', 'vodka*', 'tequila*' -ErrorAction SilentlyContinue)) {
	$last = Select-String -Path $log -Pattern "\[rafi\] (open:|back door: in you go|closed \(|a save was loaded)" | Select-Object -Last 1
	if ($last -and $last.Line -match '\] (open:|back door: in you go)') { throw "in Rafi's shop right now ($($last.Line)): leave it first; nothing was changed" }
}

$src = Join-Path $root 'mod\scripts'
$scripts = @(Get-ChildItem $src -Recurse -File | ForEach-Object { $_.FullName.Substring($src.Length + 1) })
$asi = Join-Path $Game 'plugins\audiobooks-vi.asi'

$labs = @(Get-ChildItem (Join-Path $root 'spikes') -Recurse -Filter 'audiobooks_*lab.luau' -ErrorAction SilentlyContinue)
$labsOut = @($labs | Where-Object { $Remove -or $_.Directory.Name -ne $Lab } | ForEach-Object { Join-Path $Game "scripts\$($_.Name)" })
foreach ($f in $labsOut) { if (Test-Path $f) { Remove-Item $f; Write-Host "removed $f" } }

if ($Remove) {
	foreach ($f in @($asi) + @($scripts | ForEach-Object { Join-Path $Game "scripts\$_" })) { if (Test-Path $f) { Remove-Item $f; Write-Host "removed $f" } }
	return
}

# A build older than its source would bring fixed bugs back: nothing is installed then
$built = Get-Item (Join-Path $root 'plugin\build\audiobooks-vi.asi') -ErrorAction SilentlyContinue
if (-not $built) { throw 'not built yet: run plugin\build.cmd first' }
$newest = @(Get-ChildItem (Join-Path $root 'plugin\src') -Recurse -File) + @(Get-Item (Join-Path $root 'VERSION')) | Sort-Object LastWriteTime | Select-Object -Last 1
if ($built.LastWriteTime -lt $newest.LastWriteTime) { throw "the plugin is older than $($newest.Name): run plugin\build.cmd first" }

function Copy-Changed($from, $to, $name) {
	if ((Test-Path $to) -and (Get-FileHash $from).Hash -eq (Get-FileHash $to).Hash) { Write-Host "unchanged $name"; return }
	New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
	Copy-Item $from $to -Force
	Write-Host "installed $name"
}
Copy-Changed $built.FullName $asi 'plugins\audiobooks-vi.asi'
foreach ($f in $scripts) { Copy-Changed (Join-Path $src $f) (Join-Path $Game "scripts\$f") "scripts\$f" }
foreach ($l in $labs | Where-Object { $_.Directory.Name -eq $Lab }) { Copy-Changed $l.FullName (Join-Path $Game "scripts\$($l.Name)") "scripts\$($l.Name)" }
