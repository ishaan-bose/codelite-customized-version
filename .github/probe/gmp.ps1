$ErrorActionPreference = 'Continue'
$root = $env:MSYSROOT
$env:MSYSTEM = $null
"root $root"
$env:PATH = "$root\ucrt64\bin;$root\usr\bin;$env:SystemRoot\System32"
$x = "$root\ucrt64\share\xmake\xmake.exe"
& "$root\ucrt64\bin\pkg-config.exe" --cflags --libs gmp
& "$root\ucrt64\bin\pkg-config.exe" --variable=includedir gmp
function Build($name) {
  "=== $name"
  Remove-Item -Recurse -Force C:\g\$name -ErrorAction SilentlyContinue
  New-Item -ItemType Directory C:\g\$name -Force | Out-Null
  Copy-Item .github\probe\gmp\* C:\g\$name
  Push-Location C:\g\$name
  & $x f -y -c -p mingw -a x86_64 --mingw="$root\ucrt64" 2>&1
  & $x -y -v 2>&1
  "exit $LASTEXITCODE"
  Pop-Location
}
Build plain
$env:PKG_CONFIG_SYSTEM_INCLUDE_PATH = (& "$root\ucrt64\bin\pkg-config.exe" --variable=includedir gmp)
"env $env:PKG_CONFIG_SYSTEM_INCLUDE_PATH"
& "$root\ucrt64\bin\pkg-config.exe" --cflags gmp
Build env
