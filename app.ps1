# Builds Bloodwork for Windows and installs it for whoever runs this, with an entry in the Start menu.
# Pass a folder to install there instead, without the entry. Needs Blood, LLVM, CMake, Git, Python 3 and Visual Studio's C++ tools.
param([string]$To = '')
$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot
function Must($what) { if ($LASTEXITCODE) { throw "$what failed" } }

# What Visual Studio's own prompt sets.
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw "This needs Visual Studio's C++ tools" }
cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul 2>&1 && set" | ForEach-Object { if ($_ -match '^(INCLUDE|LIB|LIBPATH|PATH|VC\w*|Windows\w*|Universal\w*|UCRTVersion|VSINSTALLDIR)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
$llvm = if (Get-Command clang -ErrorAction SilentlyContinue) { Split-Path (Get-Command clang).Source } else { "$env:ProgramFiles\LLVM\bin" }
$env:PATH = "$env:USERPROFILE\.blood\bin;$llvm;$env:PATH"
$env:BLOOD_CC = "$llvm\clang.exe"
# LLVM's own headers have to come first, and Blood takes no folder with a space in its path.
New-Item -ItemType Directory -Force .deps | Out-Null
Remove-Item .deps\clang-include -Recurse -Force -ErrorAction SilentlyContinue
$headers = if ($env:CLANG_HEADERS) { $env:CLANG_HEADERS } else { "$(& $env:BLOOD_CC -print-resource-dir)\include" }
if (!(Test-Path "$headers\immintrin.h")) { throw "LLVM's headers are missing in $headers. Install LLVM again, or set CLANG_HEADERS to where they are." }
Copy-Item $headers .deps\clang-include -Recurse
$env:INCLUDE = "$PWD\.deps\clang-include;$env:INCLUDE"

$git = (Get-Command git).Source | Split-Path | Split-Path
& "$git\bin\bash.exe" tools/setup.sh; Must 'setup.sh'
New-Item -ItemType Directory -Force build | Out-Null
blood build bloodwork.main -o build\bloodwork.exe; Must 'The build'

# Puts the icon, the manifest and the version into the program.
$version = [regex]::Match((Get-Content app.sh -Raw), 'CFBundleShortVersionString</key><string>([\d.]+)').Groups[1].Value
rc /nologo /d "PARTS=$($version -replace '\.', ','),0" /d "TEXT_=\`"$version\`"" /fo build\app.res bloodwork\win\app.rc; Must 'rc'
Add-Type -Namespace Win -Name Resources -MemberDefinition @'
[DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern IntPtr BeginUpdateResource(string file, bool clear);
[DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool UpdateResource(IntPtr h, IntPtr type, IntPtr name, ushort lang, byte[] data, int size);
[DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)] public static extern bool EndUpdateResource(IntPtr h, bool discard);
'@
$raw = [IO.File]::ReadAllBytes("$PWD\build\app.res")
$into = [Win.Resources]::BeginUpdateResource("$PWD\build\bloodwork.exe", $false)
# Each starts with its size, its head's size, and its kind and name, which are all numbers here.
for ($at = 32; $at -lt $raw.Length; $at = ($at + $head + $size + 3) -band -bnot 3) {
    $size = [BitConverter]::ToInt32($raw, $at); $head = [BitConverter]::ToInt32($raw, $at + 4)
    $data = New-Object byte[] $size; [Array]::Copy($raw, $at + $head, $data, 0, $size)
    if (![Win.Resources]::UpdateResource($into, [IntPtr][BitConverter]::ToUInt16($raw, $at + 10), [IntPtr][BitConverter]::ToUInt16($raw, $at + 14), 1033, $data, $size)) { throw 'Could not add the icon' }
}
if (![Win.Resources]::EndUpdateResource($into, $false)) { throw 'Could not add the icon' }

$own = !$To
if ($own) { $To = "$env:LOCALAPPDATA\Programs\Bloodwork" }
New-Item -ItemType Directory -Force $To | Out-Null
# A running copy keeps its own file under another name.
Remove-Item "$To\*.old" -ErrorAction SilentlyContinue
foreach ($f in 'build\bloodwork.exe', '.deps\meaning.exe', '.deps\model.bin', '.deps\dxc\dxcompiler.dll', 'bloodwork\win\icons.ttf', 'THIRD-PARTY.txt') {
    $there = "$To\$(Split-Path $f -Leaf)"
    try { Copy-Item $f $there -Force } catch { Move-Item $there "$there.$([DateTime]::Now.Ticks).old"; Copy-Item $f $there }
}
if ($own) {
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut("$env:APPDATA\Microsoft\Windows\Start Menu\Programs\Bloodwork.lnk")
    $link.TargetPath = "$To\bloodwork.exe"; $link.WorkingDirectory = $To; $link.Save()
}
"Installed $To"
