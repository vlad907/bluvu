# Tries a package on a throwaway Windows machine (the "Windows package" workflow): installs a media
# server and a screen PC side by side, checks they work together, updates and removes them.
# It changes machine settings and the hosts file: don't run it on a PC anybody uses.
param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference = "Stop"
if (-not $env:GITHUB_ACTIONS) { throw "Only for GitHub's throwaway machines." }
$Server = "$env:ProgramFiles\Bluvu Mosaic"
$Screen = "$env:ProgramFiles\Bluvu Mosaic Screen"
$installer = Join-Path $Package "install-package.ps1"
$version = (Get-Content (Join-Path $Package "PACKAGE-VERSION.txt") -TotalCount 1).Trim()

function Check([string]$What, [bool]$Ok, $Got = "") {
    if (-not $Ok) { Write-Host "::error title=package::$What (got: $Got)"; throw "$What (got: $Got)" }
    Write-Host "ok   $What"
}
# As the .bat files run it: its own Windows PowerShell.
function Install([string[]]$More) {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $installer @More | Out-Host
    return $LASTEXITCODE
}
function Until([int]$Seconds, [scriptblock]$Test) {
    $end = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $end) { try { if (& $Test) { return $true } } catch {}; Start-Sleep -Seconds 2 }
    return $false
}

[Environment]::SetEnvironmentVariable("MOSAIC_SOFTWARE_GPU", "1", "Machine")
$env:MOSAIC_SOFTWARE_GPU = "1"
# The dashboard treats this PC's own name as "the engine runs here"; another name makes it a remote one.
Add-Content "$env:SystemRoot\System32\drivers\etc\hosts" "`r`n127.0.0.1 bluvu-media"

Write-Host "---- media server"
Check "media server installs" ((Install @("-Role", "Server", "-NdiSilent")) -eq 0)
$u = Invoke-RestMethod http://127.0.0.1:8090/api/system/update
Check "the engine reports the package's version" ($u.server.version -eq $version) $u.server.version
Check "the editor doesn't offer to update a packaged server" ($u.server.canUpdate -eq $false) $u.server.canUpdate
$log = Get-Content "$Server\logs\mosaic-engine.log" -Raw
Check "the engine runs with NDI" ($log -match "\[ndi\] NDI") (($log -split "`n" | Select-String "\[ndi\]") -join " ")
$page = Invoke-WebRequest -UseBasicParsing http://127.0.0.1:8090/
Check "the editor's page is served" ($page.StatusCode -eq 200 -and $page.Content -match "/assets/") $page.StatusCode
$files = @((Invoke-RestMethod http://127.0.0.1:8090/api/receiver/package).files.name)
Check "it hands out the receiver and NDI's DLL" ($files.Count -eq 2) ($files -join ", ")
Check "its logs can be read from the editor" (@((Invoke-RestMethod http://127.0.0.1:8090/api/system/logs).logs).Count -gt 0)

Write-Host "---- another folder's install is left alone"
Check "a second media server is refused" ((Install @("-Role", "Server", "-InstallDir", "$env:ProgramFiles\Bluvu Other")) -ne 0)
Check "and nothing was copied" (-not (Test-Path "$env:ProgramFiles\Bluvu Other"))

Write-Host "---- update over the top"
New-Item -ItemType Directory -Force "$Server\mosaic-engine\data\media" | Out-Null
Set-Content "$Server\mosaic-engine\data\media\kept.txt" "x"
Set-Content "$Server\old-file.txt" "x"
$layoutFiles = @(Get-ChildItem -Recurse -File "$Server\mosaic-engine\data").Count
Check "installs again" ((Install @("-Role", "Server", "-NdiSilent")) -eq 0)
Check "the PC's media and layouts are kept" ((Test-Path "$Server\mosaic-engine\data\media\kept.txt") -and @(Get-ChildItem -Recurse -File "$Server\mosaic-engine\data").Count -ge $layoutFiles)
Check "files the new version doesn't have are gone" (-not (Test-Path "$Server\old-file.txt"))

Write-Host "---- restarted when it stops"
Get-Process mosaic_engine | Stop-Process -Force
Check "the watchdog starts the engine again" (Until 60 { (Invoke-RestMethod http://127.0.0.1:8090/api/health -TimeoutSec 2).ok })

# On one machine the two roles would share the install's tasks check, so the engine's task is
# taken away while its engine keeps running (started by hand).
Write-Host "---- screen PC"
Stop-ScheduledTask MosaicEngine; Unregister-ScheduledTask MosaicEngine -Confirm:$false
Get-Process mosaic_engine -ErrorAction SilentlyContinue | Stop-Process -Force
$engine = Start-Process "$Server\mosaic-engine\build\Release\mosaic_engine.exe" -WorkingDirectory "$Server\mosaic-engine" -PassThru -WindowStyle Hidden
Check "the engine runs for the screen PC" (Until 60 { (Invoke-RestMethod http://127.0.0.1:8090/api/health -TimeoutSec 2).ok })
# With a PIN set first, as the README says to.
$null = Invoke-RestMethod -Method Put http://127.0.0.1:8090/api/security -ContentType "application/json" -Body '{"editorPin": "2468"}'
Check "the editor has a PIN" ((Invoke-RestMethod http://127.0.0.1:8090/api/security).locked)
Check "screen PC installs" ((Install @("-Role", "Screen", "-MediaServer", "bluvu-media", "-Pin", "2468", "-InstallDir", $Screen)) -eq 0)
$py = Get-CimInstance Win32_Process -Filter "Name = 'pythonw.exe'" | Select-Object -First 1
Check "the dashboard runs on the package's own Python" ($py.ExecutablePath -like "$Screen\*") $py.ExecutablePath
$ep = @((Invoke-RestMethod http://127.0.0.1:8090/api/endpoints).endpoints | Where-Object { $_.host -eq $env:COMPUTERNAME })
Check "the media server lists it, with the Mosaic Receiver" ($ep.Count -eq 1 -and $ep[0].player -eq "mosaic") ($ep | ConvertTo-Json -Compress -Depth 4)
$dll = "$Screen\mosaic-engine\build\Release\Processing.NDI.Lib.x64.dll"
Check "it gets the receiver and NDI's DLL from the media server" (Until 90 { Test-Path $dll })
Check "its version shows on the media server" (Until 30 { @((Invoke-RestMethod http://127.0.0.1:8090/api/system/update).endpoints.version) -contains $version })
Check "the dashboard starts the receiver" (Until 60 { (Invoke-RestMethod http://127.0.0.1:8095/health -TimeoutSec 2).ok })

Write-Host "---- remove"
Check "uninstalls" ((Install @("-Uninstall", "-InstallDir", $Screen)) -eq 0)
Check "nothing starts at logon any more" (-not (Get-ScheduledTask VideoWallControl -ErrorAction SilentlyContinue))
Check "its files stay" (Test-Path "$Screen\config.json")
Stop-Process -Id $engine.Id -Force

# Last, with nothing else running: the dashboard ends any receiver it didn't start, and the
# software-drawn engine takes the processor time this test measures.
Write-Host "---- receiver's self-test"
$ErrorActionPreference = "Continue"   # its messages on stderr aren't errors
$self = & "$Screen\mosaic-engine\build\Release\mosaic_receiver.exe" --self-test 6 2>&1
$code = $LASTEXITCODE
$ErrorActionPreference = "Stop"
Check "the receiver's self-test passes" ($code -eq 0) "exit code $code; $(($self | Select-String 'FAIL') -join '; ')"
Write-Host "All checks passed."
