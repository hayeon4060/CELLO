$ErrorActionPreference = 'Stop'

Push-Location (Split-Path -Parent $PSScriptRoot)
try {
    if (-not (Test-Path '.env')) {
        Copy-Item '.env.example' '.env'
        Write-Host '.env created. Change CELLO_DB_PASSWORD before using this outside local development.'
    }

    $allowed = @(
        'CELLO_DB_NAME', 'CELLO_DB_PORT', 'CELLO_DB_URL',
        'CELLO_DB_USERNAME', 'CELLO_DB_PASSWORD'
    )
    foreach ($line in Get-Content '.env') {
        if ($line -match '^\s*([A-Z0-9_]+)\s*=\s*(.*)\s*$' -and $allowed -contains $Matches[1]) {
            [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2], 'Process')
        }
    }

    docker compose --env-file .env up -d --wait postgres
    .\gradlew.bat bootRun
}
finally {
    Pop-Location
}
