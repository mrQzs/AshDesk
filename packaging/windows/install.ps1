<#
.SYNOPSIS
  Install AshDesk from the unpacked ZIP. Run from an elevated PowerShell.
.DESCRIPTION
  Copies the package to -Destination, adds the "AshDesk" Windows Firewall rules,
  creates the Start-menu shortcut, registers the uninstaller and downloads
  Cisco's OpenH264 DLL. Drivers and the service are installed only on request:
  -Drivers vdisplay,vaudio and -Service. Running the script again (also from the
  install directory) adds a driver or the service later. Copying a package over an
  existing install first stops the service and every program running from its bin\,
  and starts the service again afterwards.
  -InPlace installs from where the package is, without copying it and without touching
  the Start-menu shortcut or the uninstaller registration: the desktop UI runs it like
  this, so a portable copy (an unpacked ZIP) gets a service or a driver but no Start-menu
  entry and no "Installed apps" entry.
  -DryRun (alias -WhatIf) prints every action without changing anything.
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install.ps1 -DryRun
.EXAMPLE
  powershell -ExecutionPolicy Bypass -File .\install.ps1 -Drivers vdisplay -Service -ServiceHostArgs "--psk-file C:\ProgramData\AshDesk\psk.txt --inject"
#>
#Requires -PSEdition Desktop
[CmdletBinding()]
param(
    [string]$Destination = (Join-Path $env:ProgramFiles 'AshDesk'),
    # Overrides -Destination with this script's directory (see the description).
    [switch]$InPlace,
    # Development drivers are test-signed: the .cer goes into LocalMachine Root and TrustedPublisher.
    [string]$TestCertificate,
    # Drivers are installed on demand, none by default: vdisplay (adrd_host --capture idd) and/or
    # vaudio (remote microphone). "powershell -File" passes "a,b" as one string, so it is split below.
    [string[]]$Drivers = @(),
    # Install adrd_svc: LocalSystem, automatic start. It starts adrd_host with -ServiceHostArgs in the
    # console session (before logon, on the lock screen and on UAC prompts) and restarts it when it exits.
    [switch]$Service,
    [string]$ServiceHostArgs = '--inject --control-indicator --pair-perm all',
    # Optional user data folder whose protected secrets are copied & re-encrypted into the machine store before installing the service.
    [string]$MigrateSecretsFrom = '',
    # Pre-seed server configuration (ashcfg1_..., "host=...,key=...", or path to a .ashcfg/.json/.ini file <= 64 KiB).
    [string]$Config = '',
    # Let the service press Ctrl+Alt+Del for the client (sets the SoftwareSASGeneration policy).
    [switch]$AllowSas,
    # Let the service own the virtual display, e.g. 1920x1080@60: plugged when the service starts and
    # kept while the host restarts or the console changes session. Needs -Drivers vdisplay.
    [string]$ServiceVirtualDisplay,
    # Automatic updates: a daily scheduled task (SYSTEM) runs "ashdesk_update apply --manifest URL".
    # The updater only takes packages signed with the key built into it and waits while a session is active.
    [string]$UpdateManifest,
    [switch]$SkipOpenH264,
    # Skip writing HKLM\...\Uninstall\AshDesk (used when MSI owns Add/Remove Programs).
    [switch]$SkipUninstallReg,
    # Optional path for driver install transcript log (created only when -Drivers is non-empty and not -DryRun).
    [string]$LogFile = (Join-Path $env:ProgramData 'AshDesk\logs\driver-install.log'),
    # Only Invoke-Main gets -WhatIf: under "powershell -File" the script scope is the global scope,
    # where a WhatIfPreference would also leak into every module imported on the way.
    [Alias('WhatIf')][switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$FirewallGroup = 'AshDesk'
$ServiceName = 'AshDeskSvc'    # default service name shared with the engine (see docs)
$UpdateTask = 'AshDesk Update'
# Install-OpenH264 and its pinned URL / hashes; get-openh264.ps1 (portable package) uses the same file
. (Join-Path $PSScriptRoot 'openh264.ps1')

function Invoke-Main {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param()
    $parsedConfig = $null
    $effectiveHostArgs = $ServiceHostArgs
    if ($Config) {
        $parsedConfig = Resolve-AshServerConfig $Config
        $effectiveHostArgs = Merge-ServiceHostConfigArgs $ServiceHostArgs $parsedConfig
    }
    $package = $PSScriptRoot
    if ($InPlace) { $Destination = $package }
    $bin = Join-Path $Destination 'bin'
    $wanted = Get-DriverNames $Drivers
    $resume = Copy-Package $package $Destination
    if ($wanted -and $TestCertificate) { Import-TestCertificate $TestCertificate }
    if ($wanted -contains 'vdisplay') {
        Install-AshDriver (Join-Path $package 'drivers\vdisplay\AshVD.inf') (Join-Path $package 'bin\adrd_vd.exe')
    }
    if ($wanted -contains 'vaudio') {
        $vaudio = Join-Path $package 'drivers\vaudio\AshVA.inf'
        if ((Test-Path $vaudio) -and (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control').SystemStartOptions -notmatch 'TESTSIGNING') {
            throw 'Virtual audio not installed: its kernel driver is test-signed and test signing is off (proto\vaudio\README.AshDesk.md).'
        }
        Install-AshDriver $vaudio (Join-Path $package 'bin\adrd_va.exe')
    }
    Add-AshFirewallRules $bin $FirewallGroup
    if (-not $InPlace) {
        if (Test-Path (Join-Path $package 'bin\ashdesk.exe')) {
            New-AshShortcut (Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'AshDesk.lnk') (Join-Path $bin 'ashdesk.exe')
        }
        if (-not $SkipUninstallReg) {
            Register-AshUninstall $Destination
        }
    }
    if (-not $SkipOpenH264) { Install-OpenH264 $bin }
    if ($parsedConfig) { Write-AshPresetConfig $parsedConfig.CanonicalAshcfg }
    if ($Service) { Install-AshService $bin $effectiveHostArgs $AllowSas $ServiceVirtualDisplay $MigrateSecretsFrom }
    elseif ($resume) { Invoke-Native sc.exe @('start', $ServiceName) }
    if ($UpdateManifest) { Register-AshUpdateTask $bin $UpdateManifest }
    if (-not $WhatIfPreference) {
        Write-Host "AshDesk installed in $Destination; remove it with $Destination\uninstall.ps1"
        # The build each installed program reports (commit, "-dirty" if built from changed sources): a stale exe shows up here
        foreach ($exe in 'adrd_host', 'adrd_client', 'adrd_svc') {
            $path = Join-Path $bin "$exe.exe"
            if (Test-Path $path) { Write-Host ('  ' + ((& $path --version) -join ' ')) }
        }
        if (-not $wanted) { Write-Host 'No driver installed. Add one when a feature needs it: install.ps1 -Drivers vdisplay (or vaudio).' }
    }
}

function Get-DriverNames([string[]]$Given) {
    $names = @($Given | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim().ToLowerInvariant() } | Where-Object { $_ })
    foreach ($name in $names) {
        if ('vdisplay', 'vaudio' -notcontains $name) { throw "-Drivers: unknown driver '$name' (vdisplay, vaudio)" }
    }
    $names
}

function Invoke-Native {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$FilePath, [string[]]$Arguments)
    if ($PSCmdlet.ShouldProcess("$FilePath $($Arguments -join ' ')", 'Run')) {
        & $FilePath @Arguments
        if ($LASTEXITCODE -ne 0) { throw "$FilePath $($Arguments -join ' ') exited with $LASTEXITCODE" }
    }
}

# Returns whether a running service had to be stopped for the copy, so the caller can start it again.
function Copy-Package {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$From, [string]$To)
    if ([IO.Path]::GetFullPath($From).TrimEnd('\') -ieq [IO.Path]::GetFullPath($To).TrimEnd('\')) { return $false }
    $resume = Stop-InstalledCopy (Join-Path $To 'bin')
    New-Item -ItemType Directory -Force $To | Out-Null
    Copy-Item -Path (Join-Path $From '*') -Destination $To -Recurse -Force
    $resume
}

# Files in use cannot be replaced, and a failed Copy-Item leaves the install half old, half new: stop the service
# running from this bin\ (its host goes with it) and every other program started from there before copying.
function Stop-InstalledCopy {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Bin)
    $prefix = $Bin.TrimEnd('\') + '\'
    $service = Get-CimInstance Win32_Service -Filter "Name='$ServiceName'" -ErrorAction SilentlyContinue
    $running = $service -and $service.State -eq 'Running' -and $service.PathName.Trim('"').StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)
    if ($running) { Stop-Service $ServiceName -Force }
    foreach ($process in Get-Process) {
        $path = $process.Path
        if ($path -and $path.StartsWith($prefix, [StringComparison]::OrdinalIgnoreCase)) {
            if (-not $WhatIfPreference) { Write-Host "Stopping $($process.ProcessName) (pid $($process.Id)) to replace its files" }
            Stop-Process -Id $process.Id -Force
        }
    }
    $running
}

function Import-TestCertificate {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Certificate)
    foreach ($store in 'Root', 'TrustedPublisher') {
        if ($PSCmdlet.ShouldProcess("Cert:\LocalMachine\$store", "Import $Certificate")) {
            Import-Certificate -FilePath $Certificate -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
        }
    }
}

function Install-AshDriver {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Inf, [string]$Tool)
    # Drivers are only installed on request, so a request that cannot be met is an error: the caller
    # (the desktop app asks "install now?") must not be told that the driver is there.
    if (-not (Test-Path $Inf)) { throw "Driver not installed: $Inf is not in this package." }
    # pnputil only stages the package, which checks its signature; the tool then creates the root
    # device (pnputil cannot) and binds the driver, so a rejected signature leaves no driverless device.
    Invoke-Native pnputil.exe @('/add-driver', $Inf)
    Invoke-Native $Tool @('install', $Inf)
}

function Add-AshFirewallRules {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Bin, [string]$Group)
    # NetSecurity cmdlets are CDXML module functions: -WhatIf given to this function does not reach
    # them, so every firewall change goes through this function's own ShouldProcess.
    foreach ($rule in Get-NetFirewallRule -Group $Group -ErrorAction SilentlyContinue) {
        if ($PSCmdlet.ShouldProcess($rule.DisplayName, 'Remove firewall rule')) { $rule | Remove-NetFirewallRule }
    }
    foreach ($exe in 'adrd_host', 'adrd_client') {
        $name = "$Group $exe (UDP in)"
        $program = Join-Path $Bin "$exe.exe"
        if ($PSCmdlet.ShouldProcess($name, "Add firewall rule: allow inbound UDP to $program")) {
            New-NetFirewallRule -DisplayName $name -Group $Group -Direction Inbound -Action Allow -Protocol UDP -Program $program | Out-Null
        }
    }
}

function New-AshShortcut {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Link, [string]$Target)
    if ($PSCmdlet.ShouldProcess($Link, "Create shortcut to $Target")) {
        $shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($Link)
        $shortcut.TargetPath = $Target
        $shortcut.WorkingDirectory = Split-Path $Target
        $shortcut.Save()
    }
}

function Register-AshUninstall {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Dir)
    # "Installed apps" entry: without it the only way to find the uninstaller is to know the directory.
    $key = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\AshDesk'
    if (-not $PSCmdlet.ShouldProcess($key, 'Register uninstaller')) { return }
    $host_exe = Join-Path $Dir 'bin\adrd_host.exe'
    New-Item -Path $key -Force | Out-Null
    Set-ItemProperty $key DisplayName 'AshDesk'
    Set-ItemProperty $key Publisher 'AshDesk'
    Set-ItemProperty $key InstallLocation $Dir
    Set-ItemProperty $key DisplayIcon $host_exe
    Set-ItemProperty $key UninstallString "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$Dir\uninstall.ps1`""
    Set-ItemProperty $key NoModify 1 -Type DWord
    Set-ItemProperty $key NoRepair 1 -Type DWord
    if (Test-Path $host_exe) { Set-ItemProperty $key DisplayVersion (Get-Item $host_exe).VersionInfo.ProductVersion }
}

function Install-AshService {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Bin, [string]$HostArgs, [bool]$Sas, [string]$VirtualDisplay, [string]$MigrateSecretsFrom = '')
    $svc = Join-Path $Bin 'adrd_svc.exe'
    if (-not $WhatIfPreference -and -not (Test-Path $svc)) {
        Write-Warning "Service skipped: $svc is not in this package."
        return
    }
    if ($MigrateSecretsFrom) {
        $hostExe = Join-Path $Bin 'adrd_host.exe'
        if (-not $WhatIfPreference -and -not (Test-Path $hostExe)) {
            throw "Secret migration failed: $hostExe is not in this package."
        }
        $pd = if ($env:ASHDESK_PROGRAMDATA) { $env:ASHDESK_PROGRAMDATA } else { $env:ProgramData }
        $svcSecrets = Join-Path $pd 'AshDesk\secrets'
        Invoke-Native $hostExe @('--migrate-service-secrets', '--from-dir', $MigrateSecretsFrom, '--data-dir', $svcSecrets)
    }
    # A second run replaces the service, so its host arguments can be changed by installing again.
    if (Get-Service $ServiceName -ErrorAction SilentlyContinue) { Invoke-Native $svc @('uninstall') }
    # Windows PowerShell 5.1 does not escape quotes inside native arguments: adrd_svc gets the host
    # arguments as one argument only if the quotes inside are backslash-escaped here.
    $arguments = @('install', '--host-exe', (Join-Path $Bin 'adrd_host.exe'), '--host-args', ($HostArgs -replace '"', '\"'))
    if ($Sas) { $arguments += '--allow-sas' }
    if ($VirtualDisplay) { $arguments += @('--vd', $VirtualDisplay) }
    Invoke-Native $svc $arguments
    Invoke-Native sc.exe @('start', $ServiceName)
}

function Test-AshBuiltInServer([string]$Endpoint) {
    $s = $Endpoint.Trim()
    return ([string]::IsNullOrEmpty($s) -or $s -eq '45.89.232.241' -or $s -eq '45.89.232.241:44200')
}

function Test-AshEndpoint([string]$Endpoint) {
    $s = $Endpoint.Trim()
    if ([string]::IsNullOrEmpty($s) -or $s -match '\s') { return $false }
    if ($s.StartsWith('[')) {
        if ($s -notmatch '^\[([^\]]+)\](?::(\d+))?$') { return $false }
        $hostIp = $Matches[1]
        if ($hostIp -match '%' ) { return $false }
        $parsedIp = [System.Net.IPAddress]::None
        if (-not [System.Net.IPAddress]::TryParse($hostIp, [ref]$parsedIp) -or $parsedIp.AddressFamily -ne [System.Net.Sockets.AddressFamily]::InterNetworkV6) {
            return $false
        }
        if ($Matches[2]) {
            $port = [int]$Matches[2]
            if ($port -lt 1 -or $port -gt 65535) { return $false }
        }
        return $true
    }
    if ($s -match '^[A-Za-z0-9._-]+(?::(\d+))?$') {
        if ($Matches[1]) {
            $port = [int]$Matches[1]
            if ($port -lt 1 -or $port -gt 65535) { return $false }
        }
        return $true
    }
    return $false
}

function Test-AshServerKey([string]$Key) {
    $k = $Key.Trim()
    if ([string]::IsNullOrEmpty($k)) { return $false }
    if ($k -match '^[0-9A-Fa-f]{64}$') { return $true }
    if ($k.Length -ne 43 -and $k.Length -ne 44) { return $false }
    if ($k.Length -eq 43 -and $k.Contains('=')) { return $false }
    if ($k.Length -eq 44 -and (-not $k.EndsWith('=') -or $k.Substring(0, 43).Contains('='))) { return $false }
    $hasStd = $k.Contains('+') -or $k.Contains('/')
    $hasUrl = $k.Contains('-') -or $k.Contains('_')
    if ($hasStd -and $hasUrl) { return $false }
    $b64 = $k.Replace('-', '+').Replace('_', '/')
    if ($b64.Length -eq 43) { $b64 += '=' }
    try {
        $bytes = [Convert]::FromBase64String($b64)
        return $bytes.Length -eq 32
    } catch {
        return $false
    }
}

function Test-AshAccountServer([string]$Value) {
    $s = $Value.Trim()
    if ([string]::IsNullOrEmpty($s)) { return $true }
    if ($s -match '\s') { return $false }
    if ($s -match '://') {
        $uri = $null
        if (-not [Uri]::TryCreate($s, [UriKind]::Absolute, [ref]$uri)) { return $false }
        if ($uri.Scheme -notin @('http', 'https')) { return $false }
        return (-not [string]::IsNullOrEmpty($uri.Host)) -and ([string]::IsNullOrEmpty($uri.UserInfo)) -and ([string]::IsNullOrEmpty($uri.Fragment))
    }
    if ($s -match '[/?#@]') { return $false }
    return Test-AshEndpoint $s
}

function Resolve-AshConfigObject($Map, [bool]$AllowExtraKeys) {
    $hasRv = $false; $hasRelay = $false; $hasKey = $false; $hasApi = $false
    $rv = ''; $relay = ''; $skey = ''; $api = ''
    foreach ($entry in $Map.GetEnumerator()) {
        $k = [string]$entry.Key
        $v = $entry.Value
        if ($null -eq $v -or ($v -isnot [string])) {
            throw "-Config: key '$k' must have a string value."
        }
        switch ($k) {
            { $_ -in @('rv', 'host', 'rendezvous', 'network/rendezvous') } {
                if ($hasRv -and $rv -ne $v.Trim()) { throw '-Config: conflicting rendezvous/host values.' }
                $hasRv = $true; $rv = $v.Trim()
            }
            { $_ -in @('relay', 'network/relay', 'network/relayServer') } {
                $hasRelay = $true; $relay = $v.Trim()
            }
            { $_ -in @('key', 'network/serverKey') } {
                $hasKey = $true; $skey = $v.Trim()
            }
            { $_ -in @('api', 'network/accountServer') } {
                $hasApi = $true; $api = $v.Trim()
            }
            default {
                if (-not $AllowExtraKeys) { throw "-Config: unknown key '$k'." }
            }
        }
    }
    if (-not ($hasRv -or $hasRelay -or $hasKey -or $hasApi)) {
        throw '-Config: no server configuration fields found.'
    }
    if ($hasRv -and $rv -and -not (Test-AshEndpoint $rv)) { throw "-Config: invalid rendezvous endpoint '$rv'." }
    if ($hasRelay -and $relay -and -not (Test-AshEndpoint $relay)) { throw "-Config: invalid relay endpoint '$relay'." }
    if ($hasKey -and $skey -and -not (Test-AshServerKey $skey)) { throw '-Config: invalid serverKey format.' }
    if ($hasApi -and $api -and -not (Test-AshAccountServer $api)) { throw "-Config: invalid accountServer '$api'." }
    if ($hasRv -and (Test-AshBuiltInServer $rv)) {
        $hasKey = $true
        $skey = ''
    }
    $canon = [ordered]@{}
    if ($hasRv) { $canon['rv'] = $rv }
    if ($hasRelay) { $canon['relay'] = $relay }
    if ($hasKey) { $canon['key'] = $skey }
    if ($hasApi) { $canon['api'] = $api }
    $jsonBytes = [System.Text.Encoding]::UTF8.GetBytes(($canon | ConvertTo-Json -Compress))
    $b64url = [Convert]::ToBase64String($jsonBytes).TrimEnd('=').Replace('+', '-').Replace('/', '_')
    return [PSCustomObject]@{
        HasRendezvous    = $hasRv
        HasRelay         = $hasRelay
        HasServerKey     = $hasKey
        HasAccountServer = $hasApi
        Rendezvous       = $rv
        Relay            = $relay
        ServerKey        = $skey
        AccountServer    = $api
        CanonicalAshcfg  = "ashcfg1_$b64url"
    }
}

function Resolve-AshConfigText([string]$Text) {
    $t = $Text.Trim()
    if ([string]::IsNullOrEmpty($t)) { throw '-Config: empty configuration payload.' }
    if ($t.StartsWith('ashcfg1_', [StringComparison]::Ordinal)) {
        $payload = $t.Substring(8)
        if ([string]::IsNullOrEmpty($payload)) { throw '-Config: empty ashcfg1_ payload.' }
        $hasStd = $payload.Contains('+') -or $payload.Contains('/')
        $hasUrl = $payload.Contains('-') -or $payload.Contains('_')
        if ($hasStd -and $hasUrl) { throw '-Config: invalid mixed Base64 alphabet.' }
        $b64 = $payload.Replace('-', '+').Replace('_', '/')
        $mod = $b64.Length % 4
        if ($mod -eq 2) { $b64 += '==' }
        elseif ($mod -eq 3) { $b64 += '=' }
        elseif ($mod -eq 1) { throw '-Config: invalid Base64 length.' }
        $rawJson = [System.Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($b64))
        $t = $rawJson.Trim()
        if (-not $t.StartsWith('{')) { throw '-Config: ashcfg1_ payload must decode to a JSON object.' }
    }
    if ($t.StartsWith('{')) {
        $obj = $t | ConvertFrom-Json -ErrorAction Stop
        if ($obj -isnot [PSCustomObject]) { throw '-Config: JSON must be an object.' }
        $map = [ordered]@{}
        foreach ($prop in $obj.PSObject.Properties) { $map[$prop.Name] = $prop.Value }
        return Resolve-AshConfigObject $map $false
    }
    if ($t -match '(?:host|rv)=') {
        $parts = @($t -split '[,;]' | Where-Object { $_.Trim() })
        $map = [ordered]@{}
        foreach ($part in $parts) {
            $eq = $part.IndexOf('=')
            if ($eq -le 0) { throw "-Config: malformed pair '$part'." }
            $k = $part.Substring(0, $eq).Trim()
            $v = $part.Substring($eq + 1).Trim()
            if ($k -notin @('rv', 'host', 'relay', 'key', 'api')) { throw "-Config: unknown key '$k'." }
            $map[$k] = $v
        }
        if (-not ($map.Contains('rv') -or $map.Contains('host'))) {
            throw '-Config: key-value configuration requires host= or rv=.'
        }
        return Resolve-AshConfigObject $map $false
    }
    throw '-Config: unrecognized configuration string format.'
}

function Resolve-AshServerConfig([string]$Spec) {
    $trimmed = $Spec.Trim()
    if ([string]::IsNullOrEmpty($trimmed)) { throw '-Config cannot be empty.' }
    if (Test-Path -LiteralPath $trimmed -PathType Leaf) {
        $info = Get-Item -LiteralPath $trimmed
        if ($info.Length -le 0 -or $info.Length -gt 65536) {
            throw "-Config file '$trimmed' must be between 1 byte and 64 KiB."
        }
        $content = [System.IO.File]::ReadAllText($trimmed, [System.Text.Encoding]::UTF8)
        try {
            return Resolve-AshConfigText $content
        } catch {
            # Fall back to INI parser for desktop.ini / .ini preset files
            $section = ''
            $iniMap = [ordered]@{}
            foreach ($lineRaw in ($content -split "\r?\n")) {
                $line = $lineRaw.Trim()
                if (-not $line -or $line.StartsWith('#') -or $line.StartsWith(';')) { continue }
                if ($line -match '^\[([^\]]+)\]$') { $section = $Matches[1].Trim().ToLowerInvariant(); continue }
                $eq = $line.IndexOf('=')
                if ($eq -le 0) { continue }
                $k = $line.Substring(0, $eq).Trim()
                $v = $line.Substring($eq + 1).Trim().Trim('"')
                $fullKey = if ($section) { "$section/$k" } else { $k }
                $iniMap[$fullKey] = $v
            }
            if ($iniMap.Count -gt 0) {
                return Resolve-AshConfigObject $iniMap $true
            }
            throw
        }
    }
    return Resolve-AshConfigText $trimmed
}

function Merge-ServiceHostConfigArgs([string]$HostArgs, $ParsedConfig) {
    $extra = @()
    if ($ParsedConfig.HasRendezvous -and $ParsedConfig.Rendezvous -and ($HostArgs -notmatch '(?:^|\s)--rendezvous(?:\s|=|$)')) {
        $extra += @('--rendezvous', $ParsedConfig.Rendezvous)
    }
    if ($ParsedConfig.HasRelay -and $ParsedConfig.Relay -and ($HostArgs -notmatch '(?:^|\s)--relay(?:\s|=|$)')) {
        $extra += @('--relay', $ParsedConfig.Relay)
    }
    if ($ParsedConfig.HasServerKey -and $ParsedConfig.ServerKey -and ($HostArgs -notmatch '(?:^|\s)--server-key(?:\s|=|$)')) {
        $extra += @('--server-key', $ParsedConfig.ServerKey)
    }
    if ($extra.Count -eq 0) { return $HostArgs }
    $suffix = $extra -join ' '
    if ([string]::IsNullOrWhiteSpace($HostArgs)) { return $suffix }
    return "$HostArgs $suffix"
}

function Write-AshPresetConfig([string]$CanonicalAshcfg) {
    $presetDir = Join-Path $env:ProgramData 'AshDesk'
    $presetFile = Join-Path $presetDir 'preset.ashcfg'
    if ($PSCmdlet.ShouldProcess($presetFile, "Write preset server configuration ($CanonicalAshcfg)")) {
        New-Item -ItemType Directory -Force $presetDir | Out-Null
        # Overwriting in place would keep the ACL (and owner) of a file somebody else created here first
        if (Test-Path -LiteralPath $presetFile) { Remove-Item -LiteralPath $presetFile -Force }
        $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
        [System.IO.File]::WriteAllText($presetFile, "$CanonicalAshcfg`n", $utf8NoBom)
        # The ACL of the service's log directory: SYSTEM and Administrators full control, Users read-only, no inheritance
        # from ProgramData (where Users may create files). Applied after the write; the file takes it over from the directory.
        $acl = New-Object System.Security.AccessControl.DirectorySecurity
        $acl.SetSecurityDescriptorSddlForm('D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;FR;;;BU)', 'Access')
        [System.IO.Directory]::SetAccessControl($presetDir, $acl)
    }
}

function Register-AshUpdateTask {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Bin, [string]$Manifest)
    # ScheduledTasks cmdlets are CDXML functions like the firewall ones: they ignore an outer -WhatIf.
    if (-not $PSCmdlet.ShouldProcess($UpdateTask, "Register daily task: ashdesk_update apply --manifest $Manifest")) { return }
    $action = New-ScheduledTaskAction -Execute (Join-Path $Bin 'ashdesk_update.exe') -Argument "apply --manifest `"$Manifest`""
    # A random delay keeps a fleet of machines from asking the update server in the same minute.
    $trigger = New-ScheduledTaskTrigger -Daily -At '03:00' -RandomDelay (New-TimeSpan -Hours 2)
    $principal = New-ScheduledTaskPrincipal -UserId 'SYSTEM' -RunLevel Highest
    Register-ScheduledTask -TaskName $UpdateTask -Action $action -Trigger $trigger -Principal $principal -Force | Out-Null
}

function Test-IsAdministrator {
    $principal = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

# Dot-sourcing (". .\install.ps1") only defines the functions, for testing single steps.
if ($MyInvocation.InvocationName -ne '.') {
    if (-not $DryRun -and -not (Test-IsAdministrator)) {
        throw 'install.ps1 requires Administrator privileges (run from an elevated PowerShell or pass -DryRun).'
    }
    $wantedDrivers = Get-DriverNames $Drivers
    $logActive = ($wantedDrivers.Count -gt 0) -and (-not $DryRun) -and (-not [string]::IsNullOrWhiteSpace($LogFile))
    if ($logActive) {
        $logDir = Split-Path -Parent $LogFile
        if ($logDir) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        Start-Transcript -Path $LogFile -Force | Out-Null
    }
    try {
        Invoke-Main -WhatIf:$DryRun
    } catch {
        if ($logActive) { Write-Error $_ -ErrorAction Continue }
        throw
    } finally {
        if ($logActive) {
            try { Stop-Transcript | Out-Null } catch {}
        }
    }
}
