# 빌드한 앱(bin\Release\DeliveryCheckApp.exe)과 필요한 VC++ 런타임 DLL을
# 실행기 하나(dist\DeliveryCheck.exe)에 넣어요.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$app = Join-Path $root 'bin\Release\DeliveryCheckApp.exe'
if (-not (Test-Path $app)) { throw "앱이 없어요. 먼저 DeliveryCheck.vcxproj를 빌드해 주세요: $app" }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$vs = & $vswhere -latest -products * -property installationPath | Select-Object -First 1
$crt = Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC') -Recurse -Directory -Filter Microsoft.VC143.CRT |
       Where-Object { $_.FullName -match '\\x64\\' -and $_.FullName -notmatch 'onecore|spectre|debug' } |
       Sort-Object FullName -Descending | Select-Object -First 1
if (-not $crt) { throw 'VC++ 런타임 폴더(Microsoft.VC143.CRT)를 찾지 못했어요.' }
$dumpbin = Get-ChildItem (Join-Path $vs 'VC\Tools\MSVC') -Recurse -Filter dumpbin.exe |
           Where-Object { $_.FullName -match 'Hostx64\\x64' } | Select-Object -First 1

# 앱이 실제로 쓰는 DLL만 넣어요 (vcruntime140·vcruntime140_1은 항상).
$need = @('vcruntime140.dll', 'vcruntime140_1.dll')
if ($dumpbin) {
    $need += & $dumpbin.FullName /nologo /dependents $app | ForEach-Object { $_.Trim().ToLower() } | Where-Object { $_ -match '\.dll$' }
}
$files = @($app)
foreach ($d in ($need | Select-Object -Unique)) {
    $p = Join-Path $crt.FullName $d
    if (Test-Path $p) { $files += $p }
}
Write-Host '넣을 파일:'; $files | ForEach-Object { Write-Host "  $_" }

$payload = Join-Path $root 'Launcher\payload.bin'
$fs = [IO.File]::Create($payload)
$bw = New-Object IO.BinaryWriter($fs)
try {
    $bw.Write([uint32]$files.Count)
    foreach ($f in $files) {
        $name = [IO.Path]::GetFileName($f)
        $bw.Write([uint32]$name.Length)
        $bw.Write([Text.Encoding]::Unicode.GetBytes($name))
        $data = [IO.File]::ReadAllBytes($f)
        $bw.Write([uint32]$data.Length)
        $bw.Write($data)
    }
} finally { $bw.Close() }

$version = (Get-Content (Join-Path $root 'VERSION') -Raw).Trim()
if ($version -notmatch '^[0-9A-Za-z.\-]+$') { throw "VERSION 형식: $version" }
Set-Content -Encoding ASCII (Join-Path $root 'Launcher\version.h') "#define APP_VERSION L`"$version`""

$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
& $msbuild (Join-Path $root 'Launcher\Launcher.vcxproj') /p:Configuration=Release /p:Platform=x64 /m /v:m
if ($LASTEXITCODE) { throw '실행기 빌드 실패' }
Write-Host "완료: $(Join-Path $root 'dist\DeliveryCheck.exe')"
