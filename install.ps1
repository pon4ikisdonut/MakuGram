& {
    $ErrorActionPreference = 'Stop'
    $arch = if ($env:PROCESSOR_ARCHITEW6432) { $env:PROCESSOR_ARCHITEW6432 } else { $env:PROCESSOR_ARCHITECTURE }
    if ($arch -ne 'AMD64') { throw "No MakuGramR package for $arch." }

    $repo = 'pon4ikisdonut/MakuGram'
    $name = 'MakuGramR-Setup-x64.exe'
    $releases = Invoke-RestMethod "https://api.github.com/repos/$repo/releases?per_page=100"
    $asset = $releases | Where-Object { !$_.draft -and !$_.prerelease } |
        ForEach-Object { $_.assets } |
        Where-Object { $_.name -eq $name -and $_.state -eq 'uploaded' } |
        Select-Object -First 1
    if (!$asset) { throw 'No Windows x64 release available.' }
    if ($asset.browser_download_url -notlike "https://github.com/$repo/releases/download/*/$name") {
        throw 'Unexpected installer URL.'
    }

    $dir = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString()))
    try {
        $path = Join-Path $dir.FullName $name
        Write-Host "Downloading $($asset.browser_download_url)"
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri $asset.browser_download_url -OutFile $path
        $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash
        if ($asset.digest -ne "sha256:$hash") { throw 'Installer SHA-256 verification failed.' }
        $setup = Start-Process -FilePath $path -Wait -PassThru
        if ($setup.ExitCode -ne 0) { throw "Setup exited with code $($setup.ExitCode)." }
    } finally {
        Remove-Item -LiteralPath $dir.FullName -Recurse -Force
    }
}
