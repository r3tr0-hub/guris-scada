# Windows PowerShell 5.1 or later. No printer calls. Test data only.
$ErrorActionPreference = 'Stop'
$exe = Join-Path $PSScriptRoot 'Label.exe'
if (!(Test-Path -LiteralPath $exe -PathType Leaf)) { throw 'Build Label.exe first' }
$dir = Join-Path ([System.IO.Path]::GetTempPath()) ('SCADA-label-test-' + [Guid]::NewGuid().ToString('N'))
$sub = Join-Path $dir 'local\cdek'
[System.IO.Directory]::CreateDirectory($sub) | Out-Null
$payload = [System.IO.Path]::Combine($sub,'label.bin')
$bitmap = [System.IO.Path]::Combine($sub,'label.bmp')
$w = [IO.BinaryWriter]::new([IO.File]::Create($payload))
function Write-Field([string]$text, [int]$width) {
    $bytes = [Text.Encoding]::UTF8.GetBytes($text)
    if ($bytes.Length -ge $width) { throw 'Invalid fixture' }
    $w.Write($bytes)
    $w.Write([byte[]]::new($width - $bytes.Length))
}
try {
    $w.Write([int]4)
    $w.Write([int]100000)
    $w.Write([int]100499)
    $w.Write([int]500)
    Write-Field '' 256
    Write-Field '001234' 64
    Write-Field 'Пакет курьерский Эконом А4 (белый)' 192
    Write-Field 'ООО «Пример», 000000, г. Пример, Промышленная улица, 100с1' 384
    Write-Field 'КП-А42П 12345' 128
    Write-Field '29.02.2028' 16
    Write-Field 'Упаковщик А. А.' 128
    Write-Field 'Контролер Б. Б.' 128
    Write-Field '2А' 32
} finally {
    $w.Dispose()
}
if ((Get-Item -LiteralPath $payload).Length -ne 1344) { throw 'Invalid fixture length' }
Push-Location -LiteralPath $dir
try {
    $result = & $exe preview | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0 -or $result.ok -ne $true -or $result.spoolId -ne 0) {
        throw ('Preview failed ' + $result.error)
    }
    $raw = [IO.File]::ReadAllBytes($bitmap)
    if ($raw.Length -ne 72062 -or [BitConverter]::ToInt32($raw,18) -ne 960 -or
        [BitConverter]::ToInt32($raw,22) -ne 600 -or [BitConverter]::ToUInt16($raw,28) -ne 1) {
         throw 'Invalid BMP'
    }
    Remove-Item -LiteralPath $payload
    Write-Output $bitmap
} finally {
    Pop-Location
}
