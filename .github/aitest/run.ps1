$ErrorActionPreference = 'Stop'
$setup = Get-ChildItem installer -Recurse -Filter codelite-fork-*.exe | Select-Object -First 1
Start-Process -Wait -FilePath $setup.FullName -ArgumentList '/VERYSILENT /SP- /SUPPRESSMSGBOXES /ALLUSERS /NORESTART /DIR="C:\clfork"'
Get-ChildItem C:\clfork\bin\mxc, C:\clfork\bin\codelite-agent-*
# The runner is ARM: the lock of MXC must be the ARM one. All else is the x64 program of the installer
Invoke-WebRequest -UseBasicParsing https://registry.npmjs.org/@microsoft/mxc-sdk/-/mxc-sdk-1.3.0.tgz -OutFile mxc.tgz
tar -xzf mxc.tgz package/bin/arm64/wxc-exec.exe
Copy-Item package\bin\arm64\wxc-exec.exe C:\clfork\bin\mxc\wxc-exec.exe -Force
Copy-Item .github\aitest\drive.py C:\clfork\drive.py
$python = (Get-Command python).Source
# The runner is an administrator, and CodeLite refuses that: a normal user
$password = 'Aa1!' + [Guid]::NewGuid().ToString('N').Substring(0, 8)
net user aitest $password /add | Out-Null
$cred = New-Object System.Management.Automation.PSCredential('aitest', (ConvertTo-SecureString $password -AsPlainText -Force))
New-Item -ItemType Directory C:\out -Force | Out-Null
icacls C:\out /grant 'aitest:(OI)(CI)F' | Out-Null
$script = @"
try { Invoke-RestMethod https://claude.ai/install.ps1 | Invoke-Expression *> C:\out\claude-install.txt } catch { "$_" > C:\out\claude-install.txt }
& '$python' C:\clfork\drive.py *> C:\out\log.txt
"@
Set-Content C:\clfork\as-user.ps1 $script
$p = Start-Process powershell -ArgumentList '-NoProfile -ExecutionPolicy Bypass -File C:\clfork\as-user.ps1' -Credential $cred -WorkingDirectory C:\clfork -PassThru -LoadUserProfile
if (-not $p.WaitForExit(600000)) { 'timeout' }
Get-Content C:\out\log.txt
Get-Content C:\out\claude-install.txt
