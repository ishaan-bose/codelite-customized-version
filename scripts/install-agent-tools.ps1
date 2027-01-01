# Puts what AI agents need on Windows beside codelite-agent-guard.exe. The installer of CodeLite brings these files
# already (GitHub runs this script with -ForInstaller to make it): run it only for a build of your own.
#
#   powershell -ExecutionPolicy Bypass -File scripts\install-agent-tools.ps1 -BinDir <folder of codelite.exe>
#
# It shows what it will download and asks first. It needs no administrator rights when BinDir is in your own folders.
#
#   1. MXC (Microsoft Execution Containers), the lock itself: wxc-exec.exe from Microsoft's package on npm, in a fixed
#      version with a fixed fingerprint. It goes to <BinDir>\mxc\
#   2. Smokescreen, the gate that decides which internet addresses an agent can reach, built with Go in the version of
#      AgentGuard\gate\go.sum, as <BinDir>\codelite-agent-gate.exe
#
# Git for Windows must be installed too (CodeLite uses it for the safe points).
param(
    [Parameter(Mandatory = $true)][string]$BinDir,
    [switch]$Yes,
    # BinDir is a folder for the installer: there is no CodeLite in it
    [switch]$ForInstaller
)
$ErrorActionPreference = 'Stop'

$mxcUrl = 'https://registry.npmjs.org/@microsoft/mxc-sdk/-/mxc-sdk-1.3.0.tgz'
$mxcHash = 'sha512-E8JQKWf3D5E82lvrNF6UiCyR5NDjK7jXOokg7zZWWGmDhLTHZJ1K67Xr7XKgpfWimKEn82UJDPPHqca2WWzQ2Q=='
$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }

if (-not $ForInstaller -and -not (Test-Path (Join-Path $BinDir 'codelite-agent-guard.exe'))) {
    throw "codelite-agent-guard.exe is not in $BinDir"
}
if (-not (Get-Command go -ErrorAction SilentlyContinue)) {
    throw 'Go is needed to build the gate. Install it with: winget install GoLang.Go   Then open a new window.'
}
Write-Host "This downloads into $BinDir :"
Write-Host "  - MXC from $mxcUrl (about 42 MB)"
Write-Host '  - the source of Smokescreen from proxy.golang.org, and Go may load a newer Go (about 100 MB)'
if (-not $Yes -and (Read-Host 'Go on? (y/n)') -ne 'y') { exit 1 }

$work = Join-Path ([IO.Path]::GetTempPath()) ('codelite-agent-' + [Guid]::NewGuid())
New-Item -ItemType Directory $work | Out-Null
try {
    Write-Host '== 1/2 MXC'
    $archive = Join-Path $work 'mxc.tgz'
    Invoke-WebRequest -UseBasicParsing $mxcUrl -OutFile $archive
    $sha = [Security.Cryptography.SHA512]::Create()
    $stream = [IO.File]::OpenRead($archive)
    try { $got = 'sha512-' + [Convert]::ToBase64String($sha.ComputeHash($stream)) } finally { $stream.Close() }
    if ($got -cne $mxcHash) { throw 'The download of MXC does not have the expected fingerprint. Nothing was installed.' }
    & "$env:SystemRoot\System32\tar.exe" -xzf $archive -C $work "package/bin/$arch/wxc-exec.exe" 'package/LICENSE.md'
    if ($LASTEXITCODE -ne 0) { throw 'MXC could not be unpacked.' }
    New-Item -ItemType Directory (Join-Path $BinDir 'mxc') -Force | Out-Null
    Copy-Item (Join-Path $work "package\bin\$arch\wxc-exec.exe") (Join-Path $BinDir 'mxc\wxc-exec.exe') -Force
    Copy-Item (Join-Path $work 'package\LICENSE.md') (Join-Path $BinDir 'mxc\LICENSE.md') -Force

    Write-Host '== 2/2 Internet gate'
    $gate = Join-Path $PSScriptRoot 'gate' # installed together with CodeLite
    if (-not (Test-Path $gate)) { $gate = Join-Path $PSScriptRoot '..\AgentGuard\gate' }
    $build = Join-Path $work 'gate'
    New-Item -ItemType Directory $build | Out-Null
    Copy-Item (Join-Path $gate 'go.mod'), (Join-Path $gate 'go.sum') $build
    Push-Location $build
    try {
        $env:GOTOOLCHAIN = 'auto'
        $env:CGO_ENABLED = '0'
        # go.sum holds the fingerprints: a changed download is refused
        & go mod download github.com/stripe/smokescreen
        if ($LASTEXITCODE -ne 0) { throw 'The download of Smokescreen failed.' }
        $source = & go list -mod=readonly -m -f '{{.Dir}}' github.com/stripe/smokescreen
        Copy-Item $source (Join-Path $build 'smokescreen') -Recurse
        # Smokescreen uses one signal that Windows does not have: leave it out
        $file = Join-Path $build 'smokescreen\pkg\smokescreen\smokescreen.go'
        Set-ItemProperty $file IsReadOnly $false
        $text = [IO.File]::ReadAllText($file)
        $changed = $text.Replace('syscall.SIGUSR2, ', '')
        if ($changed -ceq $text) { throw 'Smokescreen changed: the line for Windows was not found.' }
        [IO.File]::WriteAllText($file, $changed)
        & go mod edit '-replace=github.com/stripe/smokescreen=./smokescreen'
        & go build -mod=mod -trimpath '-ldflags=-s -w' -o codelite-agent-gate.exe github.com/stripe/smokescreen
        if ($LASTEXITCODE -ne 0) { throw 'The gate could not be built.' }
        Copy-Item codelite-agent-gate.exe (Join-Path $BinDir 'codelite-agent-gate.exe') -Force
        Copy-Item (Join-Path $build 'smokescreen\LICENSE.txt') (Join-Path $BinDir 'codelite-agent-gate.LICENSE.txt') -Force
    }
    finally { Pop-Location }
}
finally { Remove-Item $work -Recurse -Force -ErrorAction SilentlyContinue }
Write-Host 'Done. Restart CodeLite to use AI agents.'
