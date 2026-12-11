<#
.SYNOPSIS
  Checks what Write-AshPresetConfig (packaging/windows/install.ps1) leaves on %ProgramData%\AshDesk and
  preset.ashcfg: only SYSTEM and Administrators may write, Users may only read.
.DESCRIPTION
  The function is taken out of install.ps1 with the PowerShell parser instead of dot-sourcing the script,
  because the script demands an elevated session and this test has to run without one. Everything happens
  under -Scratch (default: .\preset-acl-scratch), with $env:ProgramData pointed there for this process only.
  Without elevation the Administrators group is deny-only in the token, so the test cannot write into a
  directory that is already locked down; that is why the function writes the file before it locks the directory.
#>
param(
    [Parameter(Mandatory = $true)][string]$Install,
    [string]$Scratch = (Join-Path (Get-Location).Path 'preset-acl-scratch')
)
$ErrorActionPreference = 'Stop'

$parseErrors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile((Resolve-Path $Install).Path, [ref]$null, [ref]$parseErrors)
if ($parseErrors) { throw "install.ps1 does not parse: $($parseErrors[0].Message)" }
$definition = $ast.Find({ param($node) $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Write-AshPresetConfig' }, $true)
if (-not $definition) { throw 'Write-AshPresetConfig is not defined in install.ps1' }
. ([scriptblock]::Create($definition.Extent.Text))

# install.ps1 calls it from Invoke-Main, whose $PSCmdlet supplies ShouldProcess
function Invoke-WritePreset {
    [CmdletBinding(SupportsShouldProcess = $true)]
    param([string]$Text)
    Write-AshPresetConfig $Text
}

$system = 'S-1-5-18'
$administrators = 'S-1-5-32-544'
$users = 'S-1-5-32-545'
$fullControl = 0x1F01FF
# WriteData, AppendData, WriteExtendedAttributes, WriteAttributes, DeleteSubdirectoriesAndFiles, Delete, ChangePermissions, TakeOwnership
$writeBits = 0x2 -bor 0x4 -bor 0x10 -bor 0x100 -bor 0x40 -bor 0x10000 -bor 0x40000 -bor 0x80000

function Get-AclProblems([string]$Path, [bool]$IsDirectory) {
    $acl = if ($IsDirectory) { [System.IO.Directory]::GetAccessControl($Path) } else { [System.IO.File]::GetAccessControl($Path) }
    $problems = @()
    if ($IsDirectory -and -not $acl.AreAccessRulesProtected) { $problems += "$Path still inherits ACEs from its parent" }
    $granted = @{}
    foreach ($rule in $acl.GetAccessRules($true, $true, [System.Security.Principal.SecurityIdentifier])) {
        if ($rule.AccessControlType -ne 'Allow') { continue }
        $sid = $rule.IdentityReference.Value
        $rights = [int]$rule.FileSystemRights
        if (@($system, $administrators, $users) -notcontains $sid) { $problems += "$Path grants $sid ($($rule.FileSystemRights))"; continue }
        if ($sid -eq $users -and ($rights -band $writeBits) -ne 0) { $problems += "$Path lets Users write ($($rule.FileSystemRights))" }
        $granted[$sid] = [int]$granted[$sid] -bor $rights
    }
    foreach ($sid in @($system, $administrators)) {
        if (([int]$granted[$sid] -band $fullControl) -ne $fullControl) { $problems += "$Path does not give $sid full control" }
    }
    return $problems
}

function Use-ProgramData([string]$Name) {
    $env:ProgramData = Join-Path $Scratch $Name
    New-Item -ItemType Directory -Force $env:ProgramData | Out-Null
    return Join-Path $env:ProgramData 'AshDesk'
}

$failures = @()
function Assert-That([string]$Case, [string[]]$Problems) {
    if ($Problems) { $script:failures += $Problems | ForEach-Object { "[$Case] $_" } ; "FAIL $Case" } else { "PASS $Case" }
}

try {
    if (Test-Path -LiteralPath $Scratch) { throw "$Scratch already exists; remove it first" }
    $preset = 'ashcfg1_test'

    # a fresh directory
    $dir = Use-ProgramData 'fresh'
    Invoke-WritePreset $preset
    $file = Join-Path $dir 'preset.ashcfg'
    $problems = @(Get-AclProblems $dir $true) + @(Get-AclProblems $file $false)
    if ([System.IO.File]::ReadAllText($file) -ne "$preset`n") { $problems += 'preset.ashcfg has the wrong content' }
    Assert-That 'fresh directory' $problems

    # a preset.ashcfg somebody else put there first, with an explicit Users:Modify entry on the file
    $dir = Use-ProgramData 'planted'
    New-Item -ItemType Directory -Force $dir | Out-Null
    $file = Join-Path $dir 'preset.ashcfg'
    [System.IO.File]::WriteAllText($file, "planted`n")
    $planted = [System.IO.File]::GetAccessControl($file)
    $planted.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule(
        (New-Object System.Security.Principal.SecurityIdentifier($users)), 'Modify', 'Allow')))
    [System.IO.File]::SetAccessControl($file, $planted)
    Invoke-WritePreset $preset
    $problems = @(Get-AclProblems $dir $true) + @(Get-AclProblems $file $false)
    if ([System.IO.File]::ReadAllText($file) -ne "$preset`n") { $problems += 'preset.ashcfg was not replaced' }
    Assert-That 'planted file' $problems

    # -WhatIf touches nothing
    $dir = Use-ProgramData 'whatif'
    Invoke-WritePreset $preset -WhatIf | Out-Null
    Assert-That '-WhatIf' @(if (Test-Path -LiteralPath $dir) { "$dir was created under -WhatIf" })
} finally {
    if (Test-Path -LiteralPath $Scratch) {
        # the directory under test no longer lets this user write: take the ACL back as its owner, then delete
        $me = [System.Security.Principal.WindowsIdentity]::GetCurrent().User.Value
        & icacls.exe $Scratch /grant "*${me}:(OI)(CI)F" /T /C | Out-Null
        Remove-Item -LiteralPath $Scratch -Recurse -Force
    }
}

if ($failures) { $failures; exit 1 }
