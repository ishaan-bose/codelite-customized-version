$ErrorActionPreference = 'Continue'
$env:MSYSTEM = $null
$root = $env:MSYSROOT
$env:PATH = "$root\ucrt64\bin;$root\usr\bin;$env:SystemRoot\System32"
$x = "$root\ucrt64\share\xmake\xmake.exe"
$f = $root.Replace('\', '/')
foreach ($value in "$f/ucrt64/include", "$f/ucrt64/include;$f/ucrt64/bin/../include") {
  $env:PKG_CONFIG_SYSTEM_INCLUDE_PATH = $value
  "=== value $value"
  "cflags: " + (& "$root\ucrt64\bin\pkg-config.exe" --cflags gmp)
}
foreach ($value in "$f/ucrt64/include;$f/ucrt64/bin/../include") {
  $env:PKG_CONFIG_SYSTEM_INCLUDE_PATH = $value
  New-Item -ItemType Directory C:\g\b -Force | Out-Null
  Copy-Item .github\probe\gmp\* C:\g\b
  Push-Location C:\g\b
  & $x f -y -c -p mingw -a x86_64 --mingw="$root\ucrt64" 2>&1
  # as the script of CodeLite does it: does xmake say anything while it works, when its output is a pipe?
  & $x -y 2>&1
  "exit $LASTEXITCODE"
  & .\build\mingw\x86_64\release\t.exe
  Pop-Location
}
