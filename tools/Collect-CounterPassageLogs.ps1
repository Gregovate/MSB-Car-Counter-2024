#requires -Version 5.1
# Collect the two original passage logs from the active production seasons.
[CmdletBinding()]
param(
    [string]$Destination = (Join-Path $env:LOCALAPPDATA 'MSB-Recovery'),
    [string]$CarUrl = 'http://192.168.3.31',
    [string]$GateUrl = 'http://192.168.3.30'
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
Add-Type -AssemblyName System.IO.Compression.FileSystem

function Select-CounterDirectory($Base, $Directory) {
    $uri = "$Base/changeDirectory?dir=" + [uri]::EscapeDataString($Directory)
    $reply = Invoke-WebRequest -Uri $uri -UseBasicParsing -TimeoutSec 12
    if ($reply.Content.Trim() -cne "Changed directory to $Directory") {
        throw "Could not select $Directory on $Base."
    }
}

function Get-LogListing($Base, $Season, $Name) {
    Select-CounterDirectory $Base $Season
    $listing = Invoke-WebRequest -Uri "$Base/listFiles" -UseBasicParsing -TimeoutSec 30
    $lines = $listing.Content -split '\r?\n'
    if ($lines[0] -cne "Files in ${Season}:") { throw "File Manager changed directories." }
    $rows = @($lines | Where-Object { $_.StartsWith("$Name`t", [StringComparison]::OrdinalIgnoreCase) })
    if ($rows.Count -ne 1 -or ($rows[0] -split "`t")[1] -notmatch '^\d+$') {
        throw "Missing or invalid listing for $Season/$Name."
    }
    return $rows[0]
}

function Save-PassageLog($Base, $Device, $Root, $Name, $Folder) {
    $Base = $Base.TrimEnd('/')
    $status = Invoke-RestMethod -Uri "$Base/storageStatus" -TimeoutSec 12
    $season = [string]$status.seasonFolder
    if ($status.device -cne $Device -or $status.sdAvailable -ne $true -or $season -cnotmatch "^/$Root/[0-9]{4}$") {
        throw "Expected $Device with an available production SD at $Base."
    }

    $before = Get-LogListing $Base $season $Name
    $expected = [long](($before -split "`t")[1])
    # A download is relative to the device's shared File Manager directory.
    # Select root and use the season-qualified path to avoid same-name files in other seasons.
    Select-CounterDirectory $Base '/'
    $relative = ($season.TrimStart('/') + '/' + $Name)
    $uri = "$Base/download?filename=" + [uri]::EscapeDataString($relative)
    $part = Join-Path $Folder ($Name + '.part')
    try {
        Invoke-WebRequest -Uri $uri -OutFile $part -UseBasicParsing -TimeoutSec 120
    } finally {
        # Restore the season selection and check the file's size and SD timestamp.
        $after = Get-LogListing $Base $season $Name
    }
    if ($before -cne $after -or (Get-Item -LiteralPath $part).Length -ne $expected) {
        throw "$relative changed during capture or the transfer was incomplete."
    }
    $file = Join-Path $Folder $Name
    [IO.File]::Move($part, $file)
    Write-Host "Collected $Device $season/$Name ($expected bytes)"
    return $file
}

$run = 'CounterPassageLogs-{0}-{1}' -f (Get-Date -Format 'yyyyMMdd-HHmmss'), ([guid]::NewGuid().ToString('N').Substring(0,8))
$parent = [IO.Directory]::CreateDirectory($Destination).FullName
$folder = (New-Item -ItemType Directory -Path $parent -Name $run).FullName
$devices = @(
    @{Base=$CarUrl; Device='espCarCounter'; Root='CC'; Name='EnterLog.csv'}
    @{Base=$GateUrl; Device='espGateCounter'; Root='GC'; Name='ExitLog.csv'}
)
$files = @(foreach ($counter in $devices) {
    for ($attempt = 1; $attempt -le 2; $attempt++) {
        try {
            Save-PassageLog @counter -Folder $folder
            break
        } catch {
            Write-Warning "$($counter.Device) attempt ${attempt}: $($_.Exception.Message)"
            if ($attempt -eq 1) { Start-Sleep -Seconds 1 }
        }
    }
})
if (!$files.Count) { throw "Neither log could be collected. See the device errors above." }

# Publish the ZIP only after both the member count and member hashes verify.
$suffix = if ($files.Count -eq 2) { '' } else { '-PARTIAL' }
$zip = "$folder$suffix.zip"
$pending = Join-Path $folder 'upload.zip'
Compress-Archive -LiteralPath $files -DestinationPath $pending
$archive = [IO.Compression.ZipFile]::OpenRead($pending)
try {
    if ($archive.Entries.Count -ne $files.Count) { throw 'Unexpected ZIP member count.' }
    foreach ($file in $files) {
        $name = [IO.Path]::GetFileName($file)
        $stream = $archive.GetEntry($name).Open()
        try { $hash = (Get-FileHash -InputStream $stream -Algorithm SHA256).Hash }
        finally { $stream.Dispose() }
        if ($hash -ne (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash) { throw "ZIP verification failed for $name." }
    }
} finally {
    $archive.Dispose()
}
[IO.File]::Move($pending, $zip)
Write-Host "ZIP to upload: $zip"
# Only remove this run's scratch files after publishing the verified archive.
Remove-Item -LiteralPath $folder -Recurse -Force
if ($files.Count -ne 2) { throw "Partial capture. The ZIP contains one verified log. See the device error above." }
