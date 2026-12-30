$ErrorActionPreference = 'Continue'
$arch = if ($env:PROCESSOR_ARCHITECTURE -eq 'ARM64') { 'arm64' } else { 'x64' }
[Environment]::OSVersion.Version.ToString()
(Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion') | Select-Object ProductName, DisplayVersion, CurrentBuild, UBR | Format-List
New-Item -ItemType Directory C:\probe\bin, C:\probe\work -Force | Out-Null
Invoke-WebRequest -UseBasicParsing https://registry.npmjs.org/@microsoft/mxc-sdk/-/mxc-sdk-1.3.0.tgz -OutFile C:\probe\mxc.tgz
tar -xzf C:\probe\mxc.tgz -C C:\probe
$wxc = "C:\probe\package\bin\$arch\wxc-exec.exe"
'--- probe'
& $wxc --probe
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
$vcarch = if ($arch -eq 'arm64') { 'arm64' } else { 'x64' }
cmd /c "`"$vs\VC\Auxiliary\Build\vcvarsall.bat`" $vcarch && cl /nologo /MT /EHsc /Fe:C:\probe\bin\probe.exe /Fo:C:\probe\bin\ .github\probe\probe.cpp user32.lib"
'--- outside'
C:\probe\bin\probe.exe set
C:\probe\bin\probe.exe
foreach ($clip in 'none', 'all') {
  foreach ($case in @(@('set','check'), @('clear','check'), @('set','nothing'))) {
    $cfg = @{ version = '1.0.0'; containerId = "p-$clip-$($case[0])-$($case[1])"; containment = 'processcontainer'
      process = @{ commandLine = "C:\probe\bin\probe.exe $($case[1])"; cwd = 'C:\probe\work'; env = @("SystemRoot=$env:SystemRoot", "PATH=$env:SystemRoot\System32", "LOCALAPPDATA=C:\probe\work", "APPDATA=C:\probe\work", "USERPROFILE=C:\probe\work", "TEMP=C:\probe\work", "TMP=C:\probe\work"); inheritDefaultEnv = $false; timeout = 0 }
      filesystem = @{ readwritePaths = @('C:\probe\work'); readonlyPaths = @('C:\probe\bin') }
      fallback = @{ allowDaclMutation = $false }
      ui = @{ disable = $false; clipboard = $clip; injection = $false }
      network = @{ egress = @{ default = 'deny' }; ingress = @{ default = 'deny'; hostLoopback = 'deny' } } }
    $cfg | ConvertTo-Json -Depth 8 | Set-Content -Encoding ascii C:\probe\cfg.json
    "--- clipboard=$clip before=$($case[0]) inside=$($case[1])"
    C:\probe\bin\probe.exe $case[0] | Out-Null
    & $wxc --config C:\probe\cfg.json
    "  exit $LASTEXITCODE"
    C:\probe\bin\probe.exe get
  }
}
