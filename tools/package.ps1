# Makes dist/audiobooks-vi-<version>.zip: plugins/, scripts/, README, CHANGELOG, LICENSE and third_party. Then unpacks it and compares every file.
#   powershell -File tools/package.ps1        (build first: plugin\build.cmd)
$ErrorActionPreference = 'Stop'
# Get-FileHash can be missing when another shell started this one
function Hash($file) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($file))) -replace '-' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$version = (Get-Content (Join-Path $root 'VERSION') -Raw).Trim()
$asi = Get-Item (Join-Path $root 'plugin\build\audiobooks-vi.asi') -ErrorAction SilentlyContinue
if (-not $asi) { throw 'not built yet: run plugin\build.cmd first' }
$newest = @(Get-ChildItem (Join-Path $root 'plugin\src') -Recurse -File) + @(Get-Item (Join-Path $root 'VERSION')) | Sort-Object LastWriteTime | Select-Object -Last 1
if ($asi.LastWriteTime -lt $newest.LastWriteTime) { throw "the plugin is older than $($newest.Name): run plugin\build.cmd first" }
$text = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes($asi.FullName))
if (-not $text.Contains($version)) { throw "the plugin doesn't say $version" }
# both as plain text and as Windows' two-byte text
if (($text + $text.Replace([string][char]0, '')) -match '(?i)[a-z]:\\(gta|users)\\') { throw "the plugin has a folder of this PC in it: $($Matches[0])" }

$dist = Join-Path $root 'dist'
$stage = Join-Path $dist 'stage'
$try = Join-Path $dist 'try'
foreach ($d in $stage, $try) { if (Test-Path $d) { Remove-Item $d -Recurse -Force } }
New-Item -ItemType Directory -Force (Join-Path $stage 'plugins') | Out-Null
Copy-Item $asi.FullName (Join-Path $stage 'plugins')
Copy-Item (Join-Path $root 'mod\scripts') $stage -Recurse
Copy-Item (Join-Path $root 'third_party') $stage -Recurse
foreach ($f in 'README.md', 'CHANGELOG.md', 'LICENSE') { Copy-Item (Join-Path $root $f) $stage }

$zip = Join-Path $dist "audiobooks-vi-$version.zip"
if (Test-Path $zip) { Remove-Item $zip }
# Windows' own tar: PowerShell's zip commands differ between its versions
$tar = "$env:SystemRoot\System32\tar.exe"
& $tar -a -cf $zip -C $stage (Get-ChildItem $stage -Name); if ($LASTEXITCODE) { throw 'making the zip failed' }
New-Item -ItemType Directory -Force $try | Out-Null
& $tar -xf $zip -C $try; if ($LASTEXITCODE) { throw 'the zip does not unpack' }
$files = @(Get-ChildItem $stage -Recurse -File)
foreach ($f in $files) {
	$name = $f.FullName.Substring($stage.Length + 1)
	if ((Hash $f.FullName) -ne (Hash (Join-Path $try $name))) { throw "$name came out of the zip different" }
	Write-Host "  $name"
}
if (@(Get-ChildItem $try -Recurse -File).Count -ne $files.Count) { throw 'the zip has other files in it' }
Remove-Item $stage, $try -Recurse -Force
Write-Host "wrote dist\audiobooks-vi-$version.zip, $([math]::Round((Get-Item $zip).Length / 1KB)) KB, SHA-256 $(Hash $zip)"
