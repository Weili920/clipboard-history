param([Parameter(Mandatory=$true)][ValidatePattern('^[a-z0-9]+(-[a-z0-9]+)*$')][string]$Name,
      [string]$Tag = '')
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
function Invoke-CheckedProcess {
    param([string]$Program, [string[]]$Arguments)
    & $Program @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Program $Arguments failed ($LASTEXITCODE)" }
}
$header = Get-Content -LiteralPath src/version.h -Raw
if ($header -notmatch '(?m)^\s*#define\s+APP_VERSION\s+"([0-9]+\.[0-9]+\.[0-9]+)"') { throw 'Invalid version header' }
$version = $Matches[1]
if ($Tag -and $Tag -cne "v$version") { throw "Tag must be v$version" }
if ($Tag) {
    $notes = [IO.File]::ReadAllBytes((Resolve-Path 'docs/RELEASE.md').Path)
    if ([string]::IsNullOrWhiteSpace([Text.Encoding]::UTF8.GetString($notes)) -or
        ($notes.Length -ge 3 -and $notes[0] -eq 239 -and $notes[1] -eq 187 -and $notes[2] -eq 191)) {
        throw 'Expected non-empty UTF-8 release notes without BOM'
    }
}
Invoke-CheckedProcess 'node.exe' @('tests/core.test.js')
$build = @('-NoProfile','-ExecutionPolicy','Bypass','-File','.\build.ps1')
Invoke-CheckedProcess 'powershell.exe' ($build + '-Test')
$file = "out\$Name.exe"
$start = [DateTime]::UtcNow
Invoke-CheckedProcess 'powershell.exe' $build
$item = Get-Item -LiteralPath $file
if ($item.LastWriteTimeUtc -lt $start -or !$item.Length) { throw 'No fresh build' }
$v = $item.VersionInfo
$numeric = "$($v.FileMajorPart).$($v.FileMinorPart).$($v.FileBuildPart).$($v.FilePrivatePart)"
if ($v.FileVersion -ne $version -or $v.ProductVersion -ne $version -or $numeric -ne "$version.0" -or $v.OriginalFilename -cne "$Name.exe") {
    throw "EXE metadata mismatch for $Name v$version"
}
$hash = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash
Write-Output "$Name v$version SHA256 $hash"
