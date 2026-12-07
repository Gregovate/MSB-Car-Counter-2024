# Install a private ElegantOTA Pro package in an existing counter checkout.
[CmdletBinding(DefaultParameterSetName = 'Project')]
param(
    [string]$SourcePath = $env:MSB_ELEGANTOTA_SOURCE,
    [Parameter(ParameterSetName = 'Project')]
    [string[]]$ProjectPath = @('.'),
    [Parameter(Mandatory, ParameterSetName = 'Parent')]
    [string]$RepoRoot
)

$ErrorActionPreference = 'Stop'
Get-Command git -ErrorAction Stop | Out-Null

# Resolve the checkout by Git identity, so a renamed clone or a subfolder works.
# An explicit parent retains the older install-both workflow.
$counterNames = @('MSB-Car-Counter-2024', 'MSB-Gate-Counter-2025')
if ($PSCmdlet.ParameterSetName -eq 'Parent') {
    $ProjectPath = @($counterNames | ForEach-Object { Join-Path $RepoRoot $_ })
}
$repos = @(foreach ($path in $ProjectPath) {
    if (!(Test-Path -LiteralPath $path -PathType Container)) { throw "Project directory is missing: $path" }
    $root = git -C $path rev-parse --show-toplevel
    if ($LASTEXITCODE -ne 0 -or !$root) { throw "Open a terminal in the Car or Gate counter Git checkout, or supply -ProjectPath." }
    $repo = (Get-Item -LiteralPath $root).FullName
    $origin = git -C $repo remote get-url origin
    if ($LASTEXITCODE -ne 0 -or !$origin) { throw "Cannot identify the counter checkout at $repo (no origin)." }
    $name = (($origin.TrimEnd('/') -split '[/\\:]')[-1] -replace '\.git$', '')
    if ($name -notin $counterNames -or !(Test-Path -LiteralPath (Join-Path $repo 'platformio.ini') -PathType Leaf)) {
        throw "Expected a Car or Gate PlatformIO checkout at $repo. Found origin $origin."
    }
    $repo
})
$repos = @($repos | Select-Object -Unique)

if (!$SourcePath) {
    # Drive for desktop can use a different letter on each workstation.
    # Probe just the known vendor directory underneath mounted shared drives.
    $sources = @(foreach ($drive in (Get-PSDrive -PSProvider FileSystem)) {
        $shares = Join-Path $drive.Root 'Shared drives'
        foreach ($share in (Get-ChildItem -LiteralPath $shares -Directory -ErrorAction SilentlyContinue)) {
            $candidate = Join-Path $share.FullName 'Arduino Code/MSB-Gate-Counter-2024/lib/ElegantOTAPro-3-1-4'
            if (Test-Path -LiteralPath $candidate -PathType Container) { $candidate }
        }
    })
    if ($sources.Count -ne 1) {
        throw "Found $($sources.Count) matching private packages. Mount the shared drive or specify -SourcePath."
    }
    $SourcePath = $sources[0]
}

# Include the complete package (web assets, metadata, license and sources).
# Git metadata belongs to the source checkout, not to the Arduino library.
function Get-LibraryManifest([string]$Folder) {
    $result = @{}
    foreach ($file in (Get-ChildItem -LiteralPath $Folder -File -Recurse -Force)) {
        $relative = $file.FullName.Substring($Folder.Length + 1)
        if ($relative -match '(^|[\\/])\.git([\\/]|$)') { continue }
        $result[$relative] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
    }
    return $result
}

function Confirm-LibraryCopy([string]$Folder, [hashtable]$Expected) {
    $actual = Get-LibraryManifest $Folder
    if ($actual.Count -ne $Expected.Count) { throw "File count differs in $Folder. Existing files were preserved." }
    foreach ($key in $Expected.Keys) {
        if ($actual[$key] -ne $Expected[$key]) { throw "File differs in $Folder ($key). Existing files were preserved." }
    }
}

$extract = $null
try {
    if (!(Test-Path -LiteralPath $SourcePath)) { throw "Private package unavailable: $SourcePath" }
    $item = Get-Item -LiteralPath $SourcePath
    if (!$item.PSIsContainer -and $item.Extension -ieq '.zip') {
        $extract = Join-Path ([IO.Path]::GetTempPath()) ('msb-ota-' + [guid]::NewGuid())
        Expand-Archive -LiteralPath $item.FullName -DestinationPath $extract
        $item = Get-Item -LiteralPath $extract
    }
    if ($item.PSIsContainer) {
        $headers = @(Get-ChildItem -LiteralPath $item.FullName -Filter 'ElegantOTAPro.h' -File -Recurse |
            Where-Object { $_.FullName -notmatch '[/\\]__MACOSX[/\\]' })
        if ($headers.Count -ne 1) { throw "Found $($headers.Count) matching headers. Select the specific ElegantOTAPro.h from a working Pro library." }
        $item = $headers[0]
    }
    if ($item.Name -ine 'ElegantOTAPro.h') { throw 'Select the original Pro library ZIP, its folder, or ElegantOTAPro.h.' }
    $package = $item.Directory
    if ($package.Name -ieq 'src') {
        $package = $package.Parent
    } elseif (!(Test-Path -LiteralPath (Join-Path $package.FullName 'library.properties')) -and
              !(Test-Path -LiteralPath (Join-Path $package.FullName 'library.json'))) {
        throw 'The header is outside a library src folder and has no adjacent library manifest. Use the complete library from the working counter.'
    }
    $sourceFiles = Get-LibraryManifest $package.FullName
    if ($sourceFiles.Count -lt 2) { throw 'Only the header was found. Select the complete licensed library.' }
    $packageName = $package.Name
    if ($packageName -notmatch '^ElegantOTAPro[a-zA-Z0-9._-]*$') { $packageName = 'ElegantOTAPro' }

    foreach ($repo in $repos) {
        $lib = Join-Path $repo 'lib'
        if (!(Test-Path -LiteralPath (Join-Path $repo '.git')) -or !(Test-Path -LiteralPath $lib -PathType Container)) {
            throw "Counter checkout or lib folder is missing at $repo."
        }
        $existing = @(Get-ChildItem -LiteralPath $lib -Directory -Filter 'ElegantOTAPro*' |
            Where-Object { $_.Name -notmatch '^ElegantOTAPro-staging-[0-9a-f-]{36}$' })
        if ($existing.Count -gt 1) { throw "Multiple Pro library folders in $lib. Keep the intended copy there before retrying." }
        $targetName = $packageName
        if ($existing.Count) { $targetName = $existing[0].Name }
        $target = Join-Path $lib $targetName
        $tracked = @(git -C $repo ls-files -- "lib/$targetName")
        if ($LASTEXITCODE -ne 0 -or $tracked.Count) { throw "Cannot confirm $target is untracked." }
        git -C $repo check-ignore --quiet -- "lib/$targetName/"
        if ($LASTEXITCODE -ne 0) { throw "Git does not ignore $target. Stopped before copying." }

        if (Test-Path -LiteralPath $target) {
            Confirm-LibraryCopy $target $sourceFiles
        } else {
            # Stage the copy on the same volume so interruption cannot leave a partial installed library.
            $stageName = 'ElegantOTAPro-staging-' + [guid]::NewGuid()
            $stage = Join-Path $lib $stageName
            git -C $repo check-ignore --quiet -- "lib/$stageName/"
            if ($LASTEXITCODE -ne 0) { throw "Git does not ignore the staging folder in $lib." }
            try {
                [IO.Directory]::CreateDirectory($stage) | Out-Null
                foreach ($relative in $sourceFiles.Keys) {
                    $dest = Join-Path $stage $relative
                    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest)) | Out-Null
                    [IO.File]::Copy((Join-Path $package.FullName $relative), $dest)
                }
                Confirm-LibraryCopy $stage $sourceFiles
                [IO.Directory]::Move($stage, $target)
            } finally {
                if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
            }
        }
        Write-Host "READY  $target  ($($sourceFiles.Count) files verified, Git ignored)"
    }
} finally {
    if ($extract -and (Test-Path -LiteralPath $extract)) { Remove-Item -LiteralPath $extract -Recurse -Force }
}
