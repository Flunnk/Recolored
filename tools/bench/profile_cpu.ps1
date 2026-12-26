param(
    [int]$AfterSeconds = 10,
    [int]$DurationSeconds = 20,
    [int]$Top = 30
)

$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
Set-Location $root

$launcher = Join-Path $root "Paper Mario Color Splash Recompiled.exe"
$gameExe  = Join-Path $root "data-pmcs\bin\recolored.exe"
$outDir   = Join-Path $root "profiles"

if (-not (Test-Path $launcher)) {
    throw "No se encontro el launcher: $launcher"
}
if (-not (Test-Path $gameExe)) {
    throw "No se encontro el ejecutable del juego: $gameExe"
}

New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$stamp  = Get-Date -Format "yyyyMMdd-HHmmss"
$prefix = Join-Path $outDir "prof-$stamp"
$reportPath     = "${prefix}_report.txt"
$rprofPath      = "${prefix}_rprof.txt"
$foldedPath     = "${prefix}_stacks.folded"
$speedscopePath = "${prefix}_speedscope.json"

Write-Host "=== Perfilador CPU (Windows x64) ===" -ForegroundColor Cyan
Write-Host "Prefijo : $prefix"
Write-Host "Espera  : $AfterSeconds s | Duracion: $DurationSeconds s | Top: $Top"
Write-Host "Lanzando el juego... cuando termines la escena/cinematica, cierra el juego."
Write-Host ""

$env:WWHD_SAMPLE_THREADS = $prefix
$env:WWHD_SAMPLE_AFTER   = "$AfterSeconds"
$env:WWHD_SAMPLE_SECONDS = "$DurationSeconds"
$env:WWHD_PROFILE        = "1"

Start-Process -FilePath $launcher -WorkingDirectory $root

# Esperar a que arranque recolored.exe (hasta 60 s) y luego a que termine.
$started = $false
for ($i = 0; $i -lt 60; $i++) {
    $proc = Get-Process -Name "recolored" -ErrorAction SilentlyContinue
    if ($proc) {
        $started = $true
        break
    }
    Start-Sleep -Seconds 1
}

if ($started) {
    Write-Host "Juego detectado (recolored.exe). Esperando a que se cierre..." -ForegroundColor Green
    while (Get-Process -Name "recolored" -ErrorAction SilentlyContinue) {
        Start-Sleep -Seconds 1
    }
} else {
    Write-Host "Aviso: no se detecto recolored.exe en 60 s." -ForegroundColor Yellow
}

$samplesFile = "$prefix.samples"
if (-not (Test-Path $samplesFile)) {
    Write-Host "No se genero $samplesFile (quiza el juego se cerro antes de que terminara la espera de $AfterSeconds s)." -ForegroundColor Yellow
} else {
    Write-Host ""
    Write-Host "Generando reporte de CPU..." -ForegroundColor Cyan
    python (Join-Path $root "tools\bench\thread_profile.py") $prefix --exe $gameExe --top $Top --folded $foldedPath --speedscope $speedscopePath | Tee-Object -FilePath $reportPath
    Write-Host "Reporte guardado en: $reportPath" -ForegroundColor Green
    Write-Host "Folded stacks      : $foldedPath" -ForegroundColor Green
    Write-Host "Speedscope JSON    : $speedscopePath (arrastra a https://www.speedscope.app)" -ForegroundColor Green
}

$latestLog = Join-Path $root "latest.log"
if (Test-Path $latestLog) {
    $profLines = Select-String -Path $latestLog -Pattern '^\[prof\]' | ForEach-Object { $_.Line }
    if ($profLines) {
        $profLines | Set-Content -Path $rprofPath -Encoding UTF8
        Write-Host "Lineas [prof] de latest.log guardadas en: $rprofPath" -ForegroundColor Green
    }
}

$stutterLog = Join-Path $root "data-pmcs\captures\stutter.log"
if (Test-Path $stutterLog) {
    $stutterDst = "${prefix}_stutter.log"
    Copy-Item -Path $stutterLog -Destination $stutterDst -Force
    Write-Host "Log de tirones guardado en: $stutterDst" -ForegroundColor Green
}
