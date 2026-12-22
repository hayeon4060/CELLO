$ErrorActionPreference = 'Stop'

$response = Invoke-RestMethod -Uri 'http://localhost:8080/api/health'
if ($response.status -ne 'UP' -or $response.database -ne 'UP') {
    throw "Backend or PostgreSQL is not ready: $($response | ConvertTo-Json -Compress)"
}

Write-Host "CELLO backend: $($response.status), PostgreSQL: $($response.database)"
