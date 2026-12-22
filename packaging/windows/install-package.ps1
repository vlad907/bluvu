# Installs (or updates) Bluvu Mosaic from the unzipped package. Nothing is built on the PC, and
# Git, Python, CMake, Visual Studio and the NDI SDK aren't needed.
#   -Role Server   the media server: the engine and its editor
#   -Role Screen   a PC that drives screens: the dashboard and the Mosaic Receiver
# Double-click "Install media server.bat" or "Install screen PC.bat". Run it again from a newer
# package to update: the layouts, media, settings and logs on the PC are kept.
param(
    [ValidateSet("Server", "Screen")][string]$Role = "Server",
    [string]$InstallDir = "$env:ProgramFiles\Bluvu Mosaic",
    [string]$MediaServer = "",            # Screen: name or IP of the media server
    [string]$Pin = "",                    # Screen: the editor's PIN, if it has one
    [string]$NdiRuntimeInstaller = "",    # Server: a downloaded "NDI 6 Runtime.exe", for a PC without internet
    [switch]$NdiSilent,                   # Server: no NDI installer windows. NDI's licence must have been accepted already.
    [switch]$Uninstall
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
$NdiRuntimeUrl = "https://downloads.ndi.tv/SDK/NDI_SDK/NDI%206%20Runtime.exe"
$NdiDll = "Processing.NDI.Lib.x64.dll"
$EnginePort = 8090
$Src = $PSScriptRoot
$InstallDir = $InstallDir.TrimEnd("\")

function Step($msg) { Write-Host ""; Write-Host "== $msg" -ForegroundColor Cyan }

$principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { throw "Run this as Administrator (double-click the .bat file)." }

# The tasks and programs of this install. A PC that already runs Bluvu from another folder (one
# built from source, updated with update.bat) is left alone.
$tasks = @(foreach ($name in "VideoWallControl", "MosaicEngine") {
    $task = Get-ScheduledTask -TaskName $name -ErrorAction SilentlyContinue
    if (-not $task) { continue }
    $a = $task.Actions[0]
    if ("$($a.WorkingDirectory)\" -notlike "$([WildcardPattern]::Escape($InstallDir))\*") {
        throw "This PC already runs Bluvu from $($a.WorkingDirectory). Nothing was changed. Update that one with its update.bat, or remove it first."
    }
    $name
})
if (Test-Path (Join-Path $InstallDir ".git")) { throw "$InstallDir is a git checkout, not a package. Nothing was changed. Use another -InstallDir." }

function Stop-Installed {
    foreach ($t in $tasks) { Stop-ScheduledTask -TaskName $t -ErrorAction SilentlyContinue }
    Get-CimInstance Win32_Process -Filter "Name = 'mosaic_engine.exe' OR Name = 'mosaic_receiver.exe' OR Name = 'pythonw.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith("$InstallDir\", [StringComparison]::OrdinalIgnoreCase) } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
    Start-Sleep -Seconds 2   # until Windows lets go of their files
}

if ($Uninstall) {
    Stop-Installed
    if ($tasks -contains "MosaicEngine") { & (Join-Path $InstallDir "install-engine.ps1") -Uninstall }
    if ($tasks -contains "VideoWallControl") { & (Join-Path $InstallDir "uninstall.ps1") }
    Write-Host "Bluvu no longer starts on this PC. Its files, layouts and media are still in $InstallDir; delete that folder to remove them."
    return
}

if (-not (Test-Path (Join-Path $Src "PACKAGE-VERSION.txt"))) { throw "Run this from the unzipped Bluvu-Mosaic folder." }
if ($Src.TrimEnd("\") -eq $InstallDir) { throw "Unzip the package somewhere else (Downloads, for example) and run it from there." }
$version = (Get-Content (Join-Path $Src "PACKAGE-VERSION.txt") -TotalCount 1).Trim()

if ($Role -eq "Screen") {
    if (-not $MediaServer) { $MediaServer = (Read-Host "Name or IP address of the media server").Trim() }
    if (-not $MediaServer) { throw "A screen PC needs the media server's name or IP address." }
}

# --- NDI runtime (media server) ----------------------------------------------
# It comes from NDI, not from this package. The screen PCs get theirs from the media server,
# along with the receiver. Found before anything is stopped, so that a failed download changes nothing.
function Find-NdiDll {
    $dirs = @([Environment]::GetEnvironmentVariable("NDI_RUNTIME_DIR_V6", "Machine"), "$env:ProgramFiles\NDI\NDI 6 Runtime\v6")
    foreach ($d in $dirs) { if ($d -and (Test-Path (Join-Path $d $NdiDll))) { return (Join-Path $d $NdiDll) } }
    return $null
}
$dll = $null
if ($Role -eq "Server") {
    Step "NDI runtime"
    $dll = Find-NdiDll
    if (-not $dll) {
        if (-not $NdiRuntimeInstaller) {
            $NdiRuntimeInstaller = Join-Path $env:TEMP "NDI 6 Runtime.exe"
            Write-Host "Downloading it from NDI..."
            try { Invoke-WebRequest -UseBasicParsing $NdiRuntimeUrl -OutFile $NdiRuntimeInstaller }
            catch { throw "Couldn't download the NDI runtime ($($_.Exception.Message)). Download it on another PC from $NdiRuntimeUrl and run this again with -NdiRuntimeInstaller `"C:\path\NDI 6 Runtime.exe`"." }
        }
        $sig = Get-AuthenticodeSignature $NdiRuntimeInstaller
        if ($sig.Status -ne "Valid") { throw "The NDI runtime installer isn't properly signed ($($sig.Status)). It wasn't run." }
        Write-Host "Signed by: $($sig.SignerCertificate.Subject)"
        $ndiArgs = @("/NORESTART")
        if ($NdiSilent) { $ndiArgs += "/VERYSILENT", "/SUPPRESSMSGBOXES" }
        else { Write-Host "NDI's own installer opens now. Read and accept its licence, and finish it to go on." -ForegroundColor Yellow }
        # Not -Wait: that would also wait for the web page the installer may open to be closed.
        $p = Start-Process $NdiRuntimeInstaller -ArgumentList $ndiArgs -PassThru
        $null = $p.Handle   # keeps ExitCode readable
        $p.WaitForExit()
        $dll = Find-NdiDll
        if (-not $dll) { throw "The NDI runtime isn't there after its installer ran (exit code $($p.ExitCode)). Nothing else was changed." }
    }
    Write-Host "Using $dll"
}

# --- Files --------------------------------------------------------------------
Step "Installing version $version in $InstallDir"
Stop-Installed
New-Item -ItemType Directory -Force $InstallDir | Out-Null
# Everything is replaced except what belongs to this PC: data (layouts, media, PIN), logs, config.json.
robocopy $Src $InstallDir /MIR /XD data logs /XF config.json /R:5 /W:2 /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "Copying the files failed (robocopy exit code $LASTEXITCODE)." }
$config = Join-Path $InstallDir "config.json"
if (-not (Test-Path $config)) { Copy-Item (Join-Path $Src "config.json") $config }
Get-ChildItem -Recurse -File $InstallDir -Include *.ps1, *.exe, *.dll, *.bat | Unblock-File
if ($dll) { Copy-Item $dll (Join-Path $InstallDir "mosaic-engine\build\Release\$NdiDll") }

function Wait-For([string]$Url, [int]$Seconds) {
    $deadline = (Get-Date).AddSeconds($Seconds)
    while ((Get-Date) -lt $deadline) {
        try { return Invoke-RestMethod $Url -TimeoutSec 3 } catch { Start-Sleep -Seconds 2 }
    }
    return $null
}

if ($Role -eq "Server") {
    Step "Starting the engine"
    & (Join-Path $InstallDir "install-engine.ps1") -Port $EnginePort
    # The watchdog itself may wait up to two minutes for the network first.
    if (-not (Wait-For "http://127.0.0.1:$EnginePort/api/health" 180)) {
        Get-Content (Join-Path $InstallDir "logs\mosaic-engine.log") -Tail 15 -ErrorAction SilentlyContinue | ForEach-Object { Write-Host "  $_" }
        throw "The engine didn't start. Its last lines are above; the logs are in $InstallDir\logs."
    }
    if (Select-String -Path (Join-Path $InstallDir "logs\mosaic-engine.log") -Pattern "[ndi] disabled" -SimpleMatch -Quiet) {
        throw "The engine runs, but without NDI. See $InstallDir\logs\mosaic-engine.log."
    }
    Write-Host ""
    Write-Host "Bluvu Mosaic $version is running. Editor: http://localhost:$EnginePort" -ForegroundColor Green
    Write-Host "Next: set a PIN in the editor's Settings, then run 'Install screen PC' on each PC that drives screens."
    return
}

# --- Screen PC ------------------------------------------------------------------
Step "Pointing this PC at the media server $MediaServer"
$cfg = Get-Content $config -Raw | ConvertFrom-Json
$cfg | Add-Member -Force -NotePropertyName mosaic -NotePropertyValue ([pscustomobject]@{ enabled = $true; exe_path = ""; port = $EnginePort; args = @(); host = $MediaServer })
[IO.File]::WriteAllText($config, ($cfg | ConvertTo-Json -Depth 20), (New-Object Text.UTF8Encoding $false))
& (Join-Path $InstallDir "install.ps1")
if (-not (Wait-For "http://127.0.0.1:8080/" 60)) { throw "The dashboard didn't start. See $InstallDir\logs\videowall.log." }

$api = "http://${MediaServer}:$EnginePort/api/endpoints"
$headers = @{}
if (-not $Pin) {
    # Asked for only when the editor has one.
    try { $locked = (Invoke-RestMethod "http://${MediaServer}:$EnginePort/api/security" -TimeoutSec 10).locked } catch { $locked = $false }
    if ($locked) { $Pin = (Read-Host "The editor's PIN").Trim() }
}
if ($Pin) { $headers["X-Api-Key"] = $Pin }
try {
    $list = Invoke-RestMethod $api -TimeoutSec 10
    $mine = @($list.endpoints) | Where-Object { $_.host -and $_.host.Split(".")[0] -eq $env:COMPUTERNAME } | Select-Object -First 1
    if ($mine) {
        Write-Host "The media server already knows this PC as '$($mine.name)'."
    } else {
        $body = @{ name = $env:COMPUTERNAME; host = $env:COMPUTERNAME; player = "mosaic" } | ConvertTo-Json
        $null = Invoke-RestMethod -Method Post $api -Headers $headers -ContentType "application/json" -Body $body -TimeoutSec 10
        Write-Host "Added this PC to the media server's Endpoints."
    }
    Write-Host ""
    Write-Host "Bluvu Mosaic $version is running on this PC." -ForegroundColor Green
    Write-Host "Next: choose what each screen shows in the editor, http://${MediaServer}:$EnginePort, under Endpoints."
} catch {
    Write-Warning "This PC is installed, but couldn't be added on the media server ($($_.Exception.Message))."
    Write-Warning "Run this again (check the PIN and the media server's address), or open http://${MediaServer}:$EnginePort, Endpoints, 'Set up' next to $env:COMPUTERNAME, with Player: Mosaic Receiver."
}
