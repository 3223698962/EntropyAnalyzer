$ErrorActionPreference = "Stop"

$vsvars = "D:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$root = (Get-Location).Path
$out = Join-Path $root "build-wui-manual"
$obj = Join-Path $out "obj"
New-Item -ItemType Directory -Force -Path $out, $obj | Out-Null

$wuiSources = Get-ChildItem -Path "thirdparty/wui\src" -Recurse -Filter *.cpp |
    Where-Object { $_.Name -notin @("framework_lin_impl.cpp", "listener.cpp", "udev_handler.cpp") }

$appSources = @(
    (Get-Item (Join-Path $root "src\Main.cpp")),
    (Get-Item (Join-Path $root "src\EntropyCore.cpp"))
)

$includeFlags = "/I`"$root\src`" /I`"$root\thirdparty/wui\include`" /I`"$root\thirdparty/wui\thirdparty`""
$commonFlags = "/nologo /EHsc /std:c++17 /O2 /MT /utf-8 /DWIN32 /DNDEBUG /D_WINDOWS /DNOMINMAX /DBOOST_ALL_NO_LIB"

$compileWui = @($wuiSources | ForEach-Object {
    $safeName = ($_.FullName.Substring((Join-Path $root "thirdparty/wui\src").Length + 1) -replace '[\\/:]', '_') -replace '\.cpp$', '.obj'
    "cl $commonFlags $includeFlags /c `"$($_.FullName)`" /Fo`"$obj\$safeName`""
})
$libWui = "lib /nologo /OUT:`"$out\wui.lib`" `"$obj\*.obj`""
$compileApp = @($appSources | ForEach-Object {
    $objectName = $_.BaseName + ".obj"
    "cl $commonFlags $includeFlags /c `"$($_.FullName)`" /Fo`"$obj\$objectName`""
})
$resource = "rc /I `"$root\src`" /fo `"$obj\entropy_wui.res`" `"$root\src\entropy_wui.rc`""
$boostNowide = "`"$root\thirdparty/wui\thirdparty\boost\lib\win\boost_nowide-vc143-mt-x64-1_88.lib`""
$targetExe = Join-Path $out "EntropyAnalyzerWui.exe"
$linkExe = $targetExe
if (Get-Process EntropyAnalyzerWui -ErrorAction SilentlyContinue) {
    $linkExe = Join-Path $out "EntropyAnalyzerWui.new.exe"
}
$link = "link /nologo /SUBSYSTEM:WINDOWS /OUT:`"$linkExe`" `"$obj\Main.obj`" `"$obj\EntropyCore.obj`" `"$obj\entropy_wui.res`" `"$out\wui.lib`" $boostNowide gdiplus.lib dxgi.lib Setupapi.lib user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib advapi32.lib"

$batch = Join-Path $out "build.bat"
$lines = @(
    "@echo off",
    "call `"$vsvars`"",
    "if errorlevel 1 exit /b 1"
) + $compileWui + @(
    $libWui,
    "if errorlevel 1 exit /b 1",
    "del /q `"$obj\*.obj`"",
    "if errorlevel 1 exit /b 1"
) + $compileApp + @(
    $resource,
    "if errorlevel 1 exit /b 1",
    $link,
    "if errorlevel 1 exit /b 1"
)
Set-Content -Path $batch -Value $lines -Encoding ASCII
cmd /c "`"$batch`""
