param(
    [string]$Sdk = $env:ANDROID_SDK_ROOT,
    [string]$Jdk = $env:JAVA_HOME,
    [string]$KeyStore,
    [string]$KeyAlias,
    [string]$QaKeyStore
)
$ErrorActionPreference = 'Stop'
if (!$Sdk) { throw 'Supply -Sdk or set ANDROID_SDK_ROOT.' }
if (!$Jdk) { throw 'Supply -Jdk or set JAVA_HOME.' }
$env:JAVA_HOME = $Jdk
$env:Path = "$Jdk/bin;" + $env:Path
$tools = Join-Path $Sdk 'build-tools/35.0.0'
$platform = Join-Path $Sdk 'platforms/android-35/android.jar'
$qrCore = Join-Path $PSScriptRoot 'libs/zxing-core-3.5.0.jar'
$faceRuntime = Join-Path $PSScriptRoot 'libs/onnxruntime-android-1.21.0.aar'
$output = Join-Path $PSScriptRoot 'build'
$stage = Join-Path $output ('work-' + [guid]::NewGuid().ToString('N'))
$classes = Join-Path $stage 'classes'
$dex = Join-Path $stage 'dex'
New-Item -ItemType Directory -Path $classes,$dex -Force | Out-Null
Add-Type -AssemblyName System.IO.Compression.FileSystem
$runtime = Join-Path $stage 'runtime'
[System.IO.Compression.ZipFile]::ExtractToDirectory($faceRuntime, $runtime)
$faceClasses = Join-Path $runtime 'classes.jar'

function Check-Exit($name) { if ($LASTEXITCODE -ne 0) { throw "$name failed ($LASTEXITCODE)." } }

$apkName = 'Xinyu-LOCK-1.5.1-qa.apk'
$storePassword = 'pass:android'
$keyPassword = 'pass:android'
if ($KeyStore) {
    if (!$KeyAlias -or !$env:XINYU_STORE_PASSWORD -or !$env:XINYU_KEY_PASSWORD) {
        throw 'Set -KeyAlias, XINYU_STORE_PASSWORD and XINYU_KEY_PASSWORD for enterprise signing.'
    }
    $apkName = 'Xinyu-LOCK-1.5.1.apk'
    $storePassword = 'env:XINYU_STORE_PASSWORD'
    $keyPassword = 'env:XINYU_KEY_PASSWORD'
} else {
    if ($QaKeyStore) {
        $KeyStore = (Resolve-Path -LiteralPath $QaKeyStore).ProviderPath
    } else {
        $keyDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'XinyuLock'
        if (!(Test-Path -LiteralPath $keyDir)) { New-Item -Path $keyDir -ItemType Directory | Out-Null }
        $KeyStore = Join-Path $keyDir 'qa.keystore'
    }
    $KeyAlias = 'xinyulockqa'
    if (!(Test-Path -LiteralPath $KeyStore)) {
        & "$Jdk/bin/keytool.exe" -genkeypair -noprompt -keystore $KeyStore -storepass android -keypass android -alias $KeyAlias -keyalg RSA -keysize 2048 -validity 3650 -dname 'CN=Xinyu LOCK QA'
        Check-Exit 'keytool'
    }
}

$assets = Join-Path $PSScriptRoot 'src/main/assets'
# Windows SDK native tools need relative arguments when the workspace path contains Chinese.
Push-Location $PSScriptRoot
try {
$stageRelative = 'build/' + (Split-Path $stage -Leaf)
& "$tools/aapt2.exe" compile --dir 'src/main/res' -o "$stageRelative/res.zip"
Check-Exit 'aapt2 compile'
& "$tools/aapt2.exe" link -I $platform --manifest 'src/main/AndroidManifest.xml' --version-code 151 --version-name 1.5.1 --min-sdk-version 31 --target-sdk-version 35 -o "$stageRelative/base.apk" "$stageRelative/res.zip"
Check-Exit 'aapt2 link'
$javaFiles = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'src/main/java') -Recurse -File -Filter '*.java' |
    Select-Object -ExpandProperty FullName)
& "$Jdk/bin/javac.exe" --release 8 -encoding UTF-8 -classpath "$platform;$qrCore;$faceClasses" -d $classes $javaFiles
Check-Exit 'javac'
& "$Jdk/bin/jar.exe" cf "$stage/classes.jar" -C $classes .
Check-Exit 'jar'
& "$tools/d8.bat" --min-api 31 --lib $platform --output $dex "$stage/classes.jar" $qrCore $faceClasses
Check-Exit 'd8'
& "$Jdk/bin/jar.exe" uf "$stage/base.apk" -C $dex classes.dex
Check-Exit 'APK packaging'
& "$Jdk/bin/jar.exe" uf "$stage/base.apk" -C $PSScriptRoot libs/ZXing-LICENSE.txt
Check-Exit 'License packaging'
& "$Jdk/bin/jar.exe" uf "$stage/base.apk" -C (Split-Path -Parent $assets) assets
Check-Exit 'Face model packaging'
Move-Item -LiteralPath (Join-Path $runtime 'jni') -Destination (Join-Path $runtime 'lib')
& "$Jdk/bin/jar.exe" u0f "$stage/base.apk" -C $runtime lib
Check-Exit 'Native runtime packaging'
& "$tools/zipalign.exe" -P 16 -f 4 "$stageRelative/base.apk" "$stageRelative/aligned.apk"
Check-Exit 'zipalign'
$apk = Join-Path $output $apkName
& "$tools/apksigner.bat" sign --ks $KeyStore --ks-key-alias $KeyAlias --ks-pass $storePassword --key-pass $keyPassword --out $apk "$stage/aligned.apk"
Check-Exit 'apksigner sign'
& "$tools/apksigner.bat" verify --verbose $apk
Check-Exit 'apksigner verify'
Write-Output $apk
} finally { Pop-Location }
