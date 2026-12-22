# Pixel Streaming signalling server (Epic wilbur, UE 5.8). First run downloads and builds it, later runs only start it.
param(
    [string]$Dir = "$env:LOCALAPPDATA\CELLO\signalling-UE5.8-0.1.0",
    [int]$PlayerPort = 80,
    [int]$StreamerPort = 8888,
    [int]$SfuPort = 8889
)
$ErrorActionPreference = 'Stop'

$url = 'https://github.com/EpicGamesExt/PixelStreamingInfrastructure/releases/download/UE5.8-0.1.0/UE5.8-0.1.0.zip'
$sha256 = '215a6791d2a3ab3f7e50152cfd75c5584f69cb30721668ccaa9c3c469819f1c3'
$server = Join-Path $Dir 'server'

if (-not (Test-Path "$server\dist\index.js")) {
    New-Item -ItemType Directory -Force $Dir | Out-Null
    $zip = Join-Path $Dir 'ps.zip'
    [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
    Invoke-WebRequest $url -OutFile $zip -UseBasicParsing
    if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $sha256) { throw "Checksum mismatch: $zip" }
    Expand-Archive $zip $Dir -Force

    # Copy the server out of the monorepo so npm uses the published libraries instead of building every package.
    $source = Join-Path $Dir 'PixelStreamingInfrastructure-UE5.8-0.1.0\SignallingWebServer'
    New-Item -ItemType Directory -Force $server | Out-Null
    foreach ($item in 'src', 'package.json', 'tsconfig.json') { Copy-Item (Join-Path $source $item) $server -Recurse -Force }
    Push-Location $server
    try {
        npm.cmd install --ignore-scripts --no-audit --no-fund
        if ($LASTEXITCODE) { throw 'npm install failed' }
        node node_modules/typescript/bin/tsc
        if ($LASTEXITCODE) { throw 'Build failed' }
    }
    finally { Pop-Location }
}

Write-Host "Web: ws://localhost:$PlayerPort   Unreal: ws://127.0.0.1:$StreamerPort   Stop: Ctrl+C"
Push-Location $server
try { node dist/index.js --player_port $PlayerPort --streamer_port $StreamerPort --sfu_port $SfuPort --console_messages basic }
finally { Pop-Location }
