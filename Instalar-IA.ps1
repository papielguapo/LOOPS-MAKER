# Motor opcional. Requiere Python 3.13 x64 y el lanzador py.
$ErrorActionPreference = 'Stop'
$root = Join-Path $env:LOCALAPPDATA 'papielguapo\LoopsMaker'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$python = Join-Path $root 'venv\Scripts\python.exe'
if (!(Test-Path -LiteralPath $python)) {
    py -3.13 -m venv (Join-Path $root 'venv')
    if ($LASTEXITCODE) {throw 'Instala Python 3.13 x64 con py.exe'}
}
& $python -m pip install 'onnxruntime==1.32.0' 'soundfile==0.14.0' 'numpy==2.5.5'
if ($LASTEXITCODE) {throw 'Error instalando dependencias'}
$model = Join-Path $root 'htdemucs.onnx'
$sha = 'd2b401f322558cd57d67a752ed7be3fa55178a0626011eda8ac7bb74e17280c0'
if (!(Test-Path -LiteralPath $model) -or (Get-FileHash -LiteralPath $model).Hash -ne $sha) {
    $download = Join-Path $root 'htdemucs.download'
    curl.exe --retry 2 -fSL https://huggingface.co/smank/htdemucs-onnx/resolve/main/htdemucs.onnx -o $download
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $download).Hash -ne $sha) {throw 'Descarga no verificada'}
    Move-Item -LiteralPath $download -Destination $model -Force
}
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'melodies.py') -Destination $root -Force
Write-Output 'Motor local de LOOPS MAKER instalado.'
