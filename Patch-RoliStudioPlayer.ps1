[CmdletBinding()]
param(
    [string]$Path
)

$ErrorActionPreference = 'Stop'

$DefaultTargets = @(
    'C:\Program Files\ROLI\ROLI Studio Player\ROLI Studio Player.exe',
    'C:\Program Files\Common Files\VST3\ROLI Studio Player.vst3\Contents\x86_64-win\ROLI Studio Player.vst3'
)

$Specs = @(
    @{
        Name = 'ROLI Studio Player 1.4.1 (EXE)'
        OriginalHash = 'E777EE1565C54781D2AD234942171CB31A6BE868E8205290AABF10336318F0C5'
        PatchedHash = '3A79708CFA8F44FA8F12C2C3E081FB32A6C58660DC307F059A1B515E5CDBA928'
        Patches = @(
            @{
                Rva = [uint32]0xD5A417
                Before = [byte[]](0xE8, 0x64, 0x8E, 0xBB, 0xFF)
                After = [byte[]](0xE8, 0x55, 0x02, 0x00, 0x00)
            },
            @{
                Rva = [uint32]0xD5A671
                Before = [byte[]](0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC)
                After = [byte[]](0x83, 0xFE, 0x02, 0x75, 0x03, 0xB0, 0x01, 0xC3, 0xE9, 0x02, 0x8C, 0xBB, 0xFF, 0xCC, 0xCC)
            },
            @{
                Rva = [uint32]0xEB3683
                Before = [byte[]](0x0F, 0x85, 0x99, 0x00, 0x00, 0x00)
                After = [byte[]](0x90, 0x90, 0x90, 0x90, 0x90, 0x90)
            }
        )
    },
    @{
        Name = 'ROLI Studio Player 1.4.1 (VST3)'
        OriginalHash = '6F380C1D473B4AF8007F13CF380DAD5B190896390B06E0DE985FEFAC2C95917A'
        PatchedHash = '3A8E62F879649039870902CAB4196ACC39F0C61A7E8E86F066C51AF6111B7EA5'
        Patches = @(
            @{
                Rva = [uint32]0xE93617
                Before = [byte[]](0xE8, 0xE4, 0xF6, 0xB3, 0xFF)
                After = [byte[]](0xE8, 0x55, 0x02, 0x00, 0x00)
            },
            @{
                Rva = [uint32]0xE93871
                Before = [byte[]](0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC)
                After = [byte[]](0x83, 0xFE, 0x02, 0x75, 0x03, 0xB0, 0x01, 0xC3, 0xE9, 0x82, 0xF4, 0xB3, 0xFF, 0xCC, 0xCC)
            },
            @{
                Rva = [uint32]0xF012E3
                Before = [byte[]](0x0F, 0x85, 0x99, 0x00, 0x00, 0x00)
                After = [byte[]](0x90, 0x90, 0x90, 0x90, 0x90, 0x90)
            }
        )
    }
)

function Get-UInt16([byte[]]$Bytes, [int]$Offset) {
    if ($Offset -lt 0 -or $Offset + 2 -gt $Bytes.Length) {
        throw 'The file is not a valid PE image.'
    }
    return [BitConverter]::ToUInt16($Bytes, $Offset)
}

function Get-UInt32([byte[]]$Bytes, [int]$Offset) {
    if ($Offset -lt 0 -or $Offset + 4 -gt $Bytes.Length) {
        throw 'The file is not a valid PE image.'
    }
    return [BitConverter]::ToUInt32($Bytes, $Offset)
}

function Get-FileOffset([byte[]]$Bytes, [uint32]$Rva, [int]$Length) {
    if ($Bytes.Length -lt 64 -or (Get-UInt16 $Bytes 0) -ne 0x5A4D) {
        throw 'The file is not a valid PE image.'
    }

    $peOffset = [int](Get-UInt32 $Bytes 0x3C)
    if ($peOffset -lt 0 -or $peOffset + 24 -gt $Bytes.Length) {
        throw 'The file is not a valid PE image.'
    }
    if ((Get-UInt32 $Bytes $peOffset) -ne 0x00004550) {
        throw 'The file is not a valid PE image.'
    }

    $sectionCount = [int](Get-UInt16 $Bytes ($peOffset + 6))
    $optionalSize = [int](Get-UInt16 $Bytes ($peOffset + 20))
    $sectionTable = $peOffset + 24 + $optionalSize
    if ($sectionTable + ($sectionCount * 40) -gt $Bytes.Length) {
        throw 'The PE section table is invalid.'
    }

    for ($index = 0; $index -lt $sectionCount; $index++) {
        $section = $sectionTable + ($index * 40)
        $virtualSize = [int](Get-UInt32 $Bytes ($section + 8))
        $virtualAddress = [uint64](Get-UInt32 $Bytes ($section + 12))
        $rawSize = [int](Get-UInt32 $Bytes ($section + 16))
        $rawAddress = [int](Get-UInt32 $Bytes ($section + 20))
        $mappedSize = [Math]::Max($virtualSize, $rawSize)
        $relative = [uint64]$Rva - $virtualAddress

        if ($Rva -ge $virtualAddress -and $relative -lt $mappedSize) {
            if ($relative + $Length -gt $rawSize) {
                throw "RVA 0x$($Rva.ToString('X')) has no file-backed bytes."
            }
            $fileOffset = $rawAddress + [int]$relative
            if ($fileOffset -lt 0 -or $fileOffset + $Length -gt $Bytes.Length) {
                throw "RVA 0x$($Rva.ToString('X')) is outside the file."
            }
            return $fileOffset
        }
    }

    throw "RVA 0x$($Rva.ToString('X')) is outside the PE sections."
}

function Test-Bytes([byte[]]$Bytes, [int]$Offset, [byte[]]$Expected) {
    for ($index = 0; $index -lt $Expected.Length; $index++) {
        if ($Bytes[$Offset + $index] -ne $Expected[$index]) {
            return $false
        }
    }
    return $true
}

function Invoke-PatchTarget([string]$TargetPath, [array]$Specs) {
    $resolvedPath = (Get-Item -LiteralPath $TargetPath -ErrorAction Stop).FullName
    $hash = (Get-FileHash -LiteralPath $resolvedPath -Algorithm SHA256).Hash

    $patchedSpec = $Specs | Where-Object { $_.PatchedHash -eq $hash } | Select-Object -First 1
    if ($patchedSpec) {
        Write-Output "Already patched ($($patchedSpec.Name)): $resolvedPath"
        Write-Output "SHA-256: $hash"
        return
    }

    $spec = $Specs | Where-Object { $_.OriginalHash -eq $hash } | Select-Object -First 1
    if (-not $spec) {
        throw "Refusing unsupported ROLI Studio Player 1.4.1 binary. SHA-256: $hash ($resolvedPath)"
    }

    $bytes = [IO.File]::ReadAllBytes($resolvedPath)
    foreach ($patch in $spec.Patches) {
        $offset = Get-FileOffset $bytes $patch.Rva $patch.Before.Length
        if (-not (Test-Bytes $bytes $offset $patch.Before)) {
            throw "Source bytes do not match at RVA 0x$($patch.Rva.ToString('X'))."
        }
        [Array]::Copy($patch.After, 0, $bytes, $offset, $patch.After.Length)
    }

    $backupPath = "$resolvedPath.before-equator2-presets.bak"
    if (Test-Path -LiteralPath $backupPath) {
        $backupHash = (Get-FileHash -LiteralPath $backupPath -Algorithm SHA256).Hash
        if ($backupHash -ne $spec.OriginalHash) {
            throw "Backup already exists with unexpected hash: $backupPath"
        }
    }
    else {
        $sourceStream = $null
        $backupStream = $null
        try {
            $sourceStream = [IO.File]::Open($resolvedPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
            $backupStream = [IO.FileStream]::new($backupPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
            $sourceStream.CopyTo($backupStream)
            $backupStream.Flush($true)
        }
        catch {
            if ($backupStream) {
                $backupStream.Dispose()
                $backupStream = $null
            }
            if (Test-Path -LiteralPath $backupPath) {
                Remove-Item -LiteralPath $backupPath -Force
            }
            throw
        }
        finally {
            if ($backupStream) {
                $backupStream.Dispose()
            }
            if ($sourceStream) {
                $sourceStream.Dispose()
            }
        }
    }

    $directory = [IO.Path]::GetDirectoryName($resolvedPath)
    $tempPath = Join-Path $directory ([IO.Path]::GetRandomFileName())
    try {
        [IO.File]::WriteAllBytes($tempPath, $bytes)
        if ((Get-FileHash -LiteralPath $tempPath -Algorithm SHA256).Hash -ne $spec.PatchedHash) {
            throw "Patched output hash does not match $($spec.PatchedHash)."
        }
        [IO.File]::Replace($tempPath, $resolvedPath, [NullString]::Value)
        $tempPath = $null
    }
    finally {
        if ($tempPath -and (Test-Path -LiteralPath $tempPath)) {
            Remove-Item -LiteralPath $tempPath -Force
        }
    }

    $writtenHash = (Get-FileHash -LiteralPath $resolvedPath -Algorithm SHA256).Hash
    if ($writtenHash -ne $spec.PatchedHash) {
        throw "Saved binary hash does not match $($spec.PatchedHash)."
    }

    Write-Output "Patched ($($spec.Name)): $resolvedPath"
    Write-Output "Backup: $backupPath"
    Write-Output "SHA-256: $writtenHash"
}

try {
    if ($Path) {
        Invoke-PatchTarget $Path $Specs
    }
    else {
        $targets = $DefaultTargets | Where-Object { Test-Path -LiteralPath $_ }
        if (-not $targets) {
            throw 'No default ROLI Studio Player 1.4.1 EXE or VST3 targets found.'
        }
        foreach ($target in $targets) {
            Invoke-PatchTarget $target $Specs
        }
    }
}
catch {
    Write-Error "Patch failed: $($_.Exception.Message)"
    if ($_.Exception -is [UnauthorizedAccessException]) {
        Write-Error 'Run Windows PowerShell as Administrator for the Program Files target.'
    }
    exit 1
}
