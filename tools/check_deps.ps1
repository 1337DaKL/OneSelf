# Kiểm tra quy tắc phụ thuộc của OneSelf (docs/ARCHITECTURE.md mục 1):
#   - File trong Modules\<X>\ chỉ được include: file trong chính Modules\<X>\, Core\Sdk\, pch.h/framework.h/targetver.h,
#     third_party\, và header chuẩn/hệ thống (<...>).
#   - File trong Core\ không được include bất kỳ thứ gì trong Modules\.
# Chạy:  powershell -ExecutionPolicy Bypass -File tools\check_deps.ps1
# Có thể đặt làm Pre-Build Event. Trả mã lỗi 1 nếu vi phạm.

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$modulesDir = Join-Path $root 'Modules'
$coreDir = Join-Path $root 'Core'
$sdkDir = Join-Path $coreDir 'Sdk'
$thirdParty = Join-Path $root 'third_party'
$allowedRootFiles = @('pch.h', 'framework.h', 'targetver.h') | ForEach-Object { Join-Path $root $_ }
$violations = New-Object System.Collections.Generic.List[string]

function Resolve-Include([string]$fileDir, [string]$inc) {
    $inc = $inc -replace '/', '\'
    foreach ($base in @($fileDir, $root, $thirdParty)) {
        $candidate = [System.IO.Path]::GetFullPath((Join-Path $base $inc))
        if (Test-Path -LiteralPath $candidate) { return $candidate }
    }
    return $null   # không phải file trong project -> header hệ thống/SDK (afxres.h, windows.h...)
}

function Test-Under([string]$path, [string]$dir) {
    return $path.StartsWith($dir.TrimEnd('\') + '\', [System.StringComparison]::OrdinalIgnoreCase)
}

function Get-Includes([System.IO.FileInfo]$file) {
    $n = 0
    foreach ($line in [System.IO.File]::ReadAllLines($file.FullName)) {
        $n++
        if ($line -match '^\s*#\s*include\s*"([^"]+)"') {
            [pscustomobject]@{ Line = $n; Include = $Matches[1] }
        }
    }
}

if (Test-Path $modulesDir) {
    Get-ChildItem $modulesDir -Recurse -File -Include *.h, *.hpp, *.cpp, *.rc | ForEach-Object {
        $file = $_
        $relative = $file.FullName.Substring($modulesDir.Length + 1)
        $moduleName = $relative.Split('\')[0]
        $ownDir = Join-Path $modulesDir $moduleName
        foreach ($inc in Get-Includes $file) {
            $resolved = Resolve-Include $file.DirectoryName $inc.Include
            if ($null -eq $resolved) { continue }
            $ok = (Test-Under $resolved $ownDir) -or (Test-Under $resolved $sdkDir) -or
                  (Test-Under $resolved $thirdParty) -or ($allowedRootFiles -contains $resolved)
            if (-not $ok) {
                $violations.Add("$($file.FullName):$($inc.Line): module '$moduleName' include '$($inc.Include)' (chỉ được dùng Core\Sdk và file của chính module)")
            }
        }
    }
}

Get-ChildItem $coreDir -Recurse -File -Include *.h, *.hpp, *.cpp | ForEach-Object {
    $file = $_
    foreach ($inc in Get-Includes $file) {
        $resolved = Resolve-Include $file.DirectoryName $inc.Include
        if ($null -ne $resolved -and (Test-Under $resolved $modulesDir)) {
            $violations.Add("$($file.FullName):$($inc.Line): lõi include '$($inc.Include)' thuộc Modules (lõi không được biết module cụ thể)")
        }
    }
}

if ($violations.Count -gt 0) {
    $violations | ForEach-Object { Write-Host $_ -ForegroundColor Red }
    Write-Host "Có $($violations.Count) phụ thuộc sai quy tắc." -ForegroundColor Red
    exit 1
}
Write-Host 'OK: không có phụ thuộc sai quy tắc.' -ForegroundColor Green
exit 0
