# Puts a prebuilt Windows package together from a finished build: the engine, the receiver, the
# editor, the dashboard with its own Python, and the installer. Run by the "Windows package"
# workflow after it has built mosaic-engine with the NDI SDK and the static C++ runtime.
# None of NDI's own files go in: the installer gets the NDI runtime from NDI (install-package.ps1).
param(
    [Parameter(Mandatory)][string]$Version,       # the commit it's built from, short
    [Parameter(Mandatory)][string]$OutDir,
    [string]$PythonVersion = "3.12.10"
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"
$Repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$Engine = Join-Path $Repo "mosaic-engine"
$Root = Join-Path $OutDir "Bluvu-Mosaic"
if (Test-Path $Root) { Remove-Item -Recurse -Force $Root }

function Put([string]$From, [string]$To) {
    $dest = Join-Path $Root $To
    New-Item -ItemType Directory -Force (Split-Path -Parent $dest) | Out-Null
    Copy-Item -Recurse $From $dest
}

# The same folders as the repository, so the engine, the scripts and the dashboard find each other.
foreach ($f in "mosaic_engine.exe", "mosaic_receiver.exe") { Put "$Engine\build\Release\$f" "mosaic-engine\build\Release\$f" }
Put "$Engine\ui\dist" "mosaic-engine\ui\dist"
Put "$Engine\layouts" "mosaic-engine\layouts"
Put "$Engine\run-engine.ps1" "mosaic-engine\run-engine.ps1"
foreach ($f in "videowall.py", "config.json", "static", "install.ps1", "uninstall.ps1", "install-engine.ps1") { Put "$Repo\$f" $f }
foreach ($f in "install-package.ps1", "Install media server.bat", "Install screen PC.bat", "Uninstall.bat", "README.txt") { Put "$PSScriptRoot\$f" $f }

# Python for the dashboard on the screen PCs (standard library only), signed by its makers.
$zip = Join-Path $OutDir "python-embed.zip"
Invoke-WebRequest -UseBasicParsing "https://www.python.org/ftp/python/$PythonVersion/python-$PythonVersion-embed-amd64.zip" -OutFile $zip
Expand-Archive $zip (Join-Path $Root "runtime\python")
Remove-Item $zip
$sig = Get-AuthenticodeSignature (Join-Path $Root "runtime\python\pythonw.exe")
if ($sig.Status -ne "Valid" -or $sig.SignerCertificate.Subject -notmatch "Python Software Foundation") { throw "The downloaded Python isn't signed by the Python Software Foundation ($($sig.Status))." }

# The licences of the open-source code inside the programs ask to be passed along with them.
$deps = Join-Path $Engine "build\_deps"
Put "$deps\nlohmann_json-src\LICENSE.MIT" "licenses\nlohmann-json.txt"
Put "$deps\httplib-src\LICENSE" "licenses\cpp-httplib.txt"
Put "$deps\stb-src\LICENSE" "licenses\stb.txt"
foreach ($m in "react", "react-dom", "scheduler", "loose-envify", "js-tokens") { Put "$Engine\ui\node_modules\$m\LICENSE" "licenses\$m.txt" }

$nl = "`r`n"
[IO.File]::WriteAllText((Join-Path $Root "PACKAGE-VERSION.txt"), "$Version$nl")

$ndi = Get-ChildItem -Recurse $Root | Where-Object { $_.Name -like "Processing.NDI*" }
if ($ndi) { throw "NDI's own files must not be in the package: $($ndi.Name -join ', ')" }

Write-Host "$Root  $([math]::Round((Get-ChildItem -Recurse -File $Root | Measure-Object Length -Sum).Sum / 1MB, 1)) MB"
