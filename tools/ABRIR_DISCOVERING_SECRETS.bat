@echo off
setlocal
cd /d "%~dp0"
if not exist "DiscoveringSecrets.exe" goto missing
if not exist "PrepareDestination.ps1" goto missing
if not exist "ZeroDestination.cs" goto missing
rem Scoped only to this BAT and its child processes. No registry change.
set "PSExecutionPolicyPreference=RemoteSigned"
"%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -Command "$ErrorActionPreference='Stop'; if((Get-ExecutionPolicy) -ne 'RemoteSigned'){throw ('Effective execution policy: '+(Get-ExecutionPolicy)+'. Check organizational policy; no policy changed.')} ; if(-not ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)){throw 'Run this BAT as administrator.'}; $p=Join-Path (Get-Location) 'PrepareDestination.ps1'; $z=Get-Content -LiteralPath $p -Stream Zone.Identifier -ErrorAction SilentlyContinue; if($z -match '^ZoneId=[34]$'){throw 'PrepareDestination.ps1 is marked as downloaded. Verify the source, then unblock only the trusted file in Properties, if authorized.'}; $t=$null;$e=$null; $null=[System.Management.Automation.Language.Parser]::ParseFile($p,[ref]$t,[ref]$e); if($e.Count){$e | Out-Host;throw 'Script syntax error.'}; Write-Host 'Preflight OK. No disk has been modified.'"
if errorlevel 1 goto failed
start "" /wait "%~dp0DiscoveringSecrets.exe"
exit /b %errorlevel%
:missing
echo Missing EXE or preparation scripts. Extract this patch into portable-2.0.6.
goto failed
:failed
echo No preparation was launched by this BAT.
pause
exit /b 1
