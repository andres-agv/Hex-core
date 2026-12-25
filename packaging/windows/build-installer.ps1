# Compila Hex en Release, prepara la carpeta con windeployqt y hace el
# instalador Hex-setup-x64.exe con Inno Setup. Uso, desde la raíz del repo:
#
#   powershell -ExecutionPolicy Bypass -File packaging\windows\build-installer.ps1
#
# Deja en dist\: la carpeta Hex\ (lo mismo que instala el instalador),
# Hex-setup-x64.exe, su .sha256 y hex-windows-x64.json, el manifiesto que lee
# Hex para actualizarse. Los dos últimos van como ficheros de la release.

param(
    # Lo que trae esta versión, una frase por idioma: sale en Ajustes ›
    # Actualizaciones de los Hex que se van a actualizar.
    [string]$NotesEs = "",
    [string]$NotesEn = "",
    [string]$Qt = "C:\Qt\6.11.3\msvc2022_64",
    [string]$VsDevCmd = "",
    [string]$Iscc = ""
)

# Los programas de fuera (vcvars, cmake, windeployqt) escriben avisos en stderr:
# con "Stop", PowerShell 5 los tomaría por errores. Cada paso mira su código de
# salida y lo de PowerShell lleva su -ErrorAction Stop.
$ErrorActionPreference = "Continue"
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$dist = Join-Path $root "dist"
$stage = Join-Path $dist "Hex"
$build = Join-Path $root "build-rel"

function Find-First([string[]]$candidates) {
    foreach ($c in $candidates) { if ($c -and (Test-Path $c)) { return $c } }
    return $null
}

# Visual Studio 2022: vcvars64.bat de la edición que haya.
if (-not $VsDevCmd) {
    $VsDevCmd = Find-First @(
        "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat",
        "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat")
}
if (-not $VsDevCmd) { throw "No encuentro vcvars64.bat de Visual Studio 2022." }
if (-not $Iscc) {
    $Iscc = Find-First @(
        "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe",
        "C:\Program Files (x86)\Inno Setup 6\ISCC.exe",
        "C:\Program Files\Inno Setup 6\ISCC.exe")
}
if (-not $Iscc) { throw "No encuentro ISCC.exe de Inno Setup 6." }

# La versión sale del CMakeLists: project(HexCore VERSION x.y.z ...).
$cmake = Get-Content (Join-Path $root "CMakeLists.txt") -Raw
if ($cmake -notmatch 'project\(HexCore VERSION (\d+\.\d+\.\d+)') { throw "No encuentro la versión en CMakeLists.txt." }
$version = $Matches[1]
Write-Host "Hex $version"

# 1. Compilar en Release, siempre desde cero: una carpeta de compilación vieja
# llegó a mezclar objetos de versiones distintas y el Hex resultante se caía al
# arrancar (0.5.3 y 0.5.4).
if (Test-Path $build) { Remove-Item -Recurse -Force $build -ErrorAction Stop }
cmd /c "call `"$VsDevCmd`" >nul 2>&1 && cmake -S `"$root`" -B `"$build`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=$Qt >nul && cmake --build `"$build`" --target hex-core"
if ($LASTEXITCODE -ne 0) { throw "La compilación ha fallado." }

# 2. La carpeta del programa: el exe y lo que windeployqt dice que necesita.
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage -ErrorAction Stop }
New-Item -ItemType Directory -Force $stage -ErrorAction Stop | Out-Null
Copy-Item (Join-Path $build "hex-core.exe") $stage -ErrorAction Stop
cmd /c "call `"$VsDevCmd`" >nul 2>&1 && `"$Qt\bin\windeployqt.exe`" --release --qmldir `"$root\app`" --no-translations --compiler-runtime `"$stage\hex-core.exe`" >nul"
if ($LASTEXITCODE -ne 0) { throw "windeployqt ha fallado." }
# Sin el instalador de VC ni el render por software: van las DLL de VC sueltas.
foreach ($extra in "vc_redist.x64.exe", "opengl32sw.dll", "d3dcompiler_47.dll") {
    Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $stage $extra)
}
# De WebEngine (el HTML del panel lateral) sobran las herramientas de
# desarrollador y los plugins de posición, que Hex no usa.
Remove-Item -Force -ErrorAction SilentlyContinue (Join-Path $stage "resources\qtwebengine_devtools_resources.pak")
Remove-Item -Recurse -Force -ErrorAction SilentlyContinue (Join-Path $stage "position")
if (-not (Test-Path (Join-Path $stage "QtWebEngineProcess.exe"))) { throw "windeployqt no ha puesto QtWebEngineProcess.exe." }
# Sin él, los videos del Estudio no se ven.
if (-not (Test-Path (Join-Path $stage "multimedia\ffmpegmediaplugin.dll"))) { throw "windeployqt no ha puesto Qt Multimedia." }
$vcRoot = Split-Path (Split-Path (Split-Path $VsDevCmd))
$crt = Get-ChildItem "$vcRoot\Redist\MSVC\*\x64\Microsoft.VC143.CRT" -Directory | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw "No encuentro las DLL de VC (Microsoft.VC143.CRT)." }
foreach ($dll in "msvcp140.dll", "msvcp140_1.dll", "vcruntime140.dll", "vcruntime140_1.dll") {
    Copy-Item (Join-Path $crt.FullName $dll) $stage -ErrorAction Stop
}

# Las licencias: la de Hex y las de las piezas de terceros que lleva dentro.
$licenses = Join-Path $stage "licenses"
New-Item -ItemType Directory -Force $licenses -ErrorAction Stop | Out-Null
Copy-Item (Join-Path $root "LICENSE") (Join-Path $licenses "Hex.txt") -ErrorAction Stop
Copy-Item (Join-Path $root "packaging\Qt-notice.txt") (Join-Path $licenses "Qt.txt") -ErrorAction Stop
foreach ($piece in Get-ChildItem (Join-Path $root "third_party") -Directory) {
    $text = Get-ChildItem $piece.FullName -File -Filter "LICENSE*" | Select-Object -First 1
    if (-not $text) { throw "A $($piece.Name) le falta su licencia en third_party." }
    Copy-Item $text.FullName (Join-Path $licenses "$($piece.Name).txt") -ErrorAction Stop
}

# 3. El instalador.
& $Iscc /Q "/DAppVersion=$version" "/DSourceDir=$stage" "/DOutputDir=$dist" (Join-Path $PSScriptRoot "hex.iss")
if ($LASTEXITCODE -ne 0) { throw "Inno Setup ha fallado." }
$setup = Join-Path $dist "Hex-setup-x64.exe"
$hash = (Get-FileHash $setup -Algorithm SHA256).Hash.ToLower()
[IO.File]::WriteAllText((Join-Path $dist "Hex-setup-x64.exe.sha256"), "$hash  Hex-setup-x64.exe")
# 4. El manifiesto: Hex lo busca en la última release (releases/latest/download/).
$manifest = [ordered]@{
    format = "hex-app"; version = 1
    app = [ordered]@{
        version = $version; platform = "windows-x64"
        notes = [ordered]@{ en = $NotesEn; es = $NotesEs }
        installer = [ordered]@{ name = "Hex-setup-x64.exe"; size = (Get-Item $setup).Length; sha256 = $hash
            # Absoluta: GitHub redirige el manifiesto a otro servidor y una
            # relativa se resolvería contra ese.
            url = "https://github.com/andres-agv/Hex-core/releases/download/v$version/Hex-setup-x64.exe" }
    }
}
[IO.File]::WriteAllText((Join-Path $dist "hex-windows-x64.json"), ($manifest | ConvertTo-Json -Depth 5), (New-Object Text.UTF8Encoding $false))
Write-Host "Listo: $setup"
Write-Host "SHA-256: $hash"
