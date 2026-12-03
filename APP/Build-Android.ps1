param(
    [string]$Sdk = $env:ANDROID_SDK_ROOT,
    [string]$Jdk = $env:JAVA_HOME,
    [string]$KeyStore,
    [string]$KeyAlias
)
$ErrorActionPreference = 'Stop'
if (!$Sdk) { throw 'Supply -Sdk or set ANDROID_SDK_ROOT.' }
if (!$Jdk) { throw 'Supply -Jdk or set JAVA_HOME.' }
$env:JAVA_HOME = $Jdk
$env:Path = "$Jdk/bin;" + $env:Path
$tools = Join-Path $Sdk 'build-tools/35.0.0'
$platform = Join-Path $Sdk 'platforms/android-35/android.jar'
$output = Join-Path $PSScriptRoot 'build'
$stage = Join-Path $output ('work-' + [guid]::NewGuid().ToString('N'))
$classes = Join-Path $stage 'classes'
$dex = Join-Path $stage 'dex'
New-Item -ItemType Directory -Path $classes,$dex -Force | Out-Null

function Check-Exit($name) { if ($LASTEXITCODE -ne 0) { throw "$name failed ($LASTEXITCODE)." } }

$apkName = 'Xinyu-LOCK-1.0.0-qa.apk'
$storePassword = 'pass:android'
$keyPassword = 'pass:android'
if ($KeyStore) {
    if (!$KeyAlias -or !$env:XINYU_STORE_PASSWORD -or !$env:XINYU_KEY_PASSWORD) {
        throw 'Set -KeyAlias, XINYU_STORE_PASSWORD and XINYU_KEY_PASSWORD for enterprise signing.'
    }
    $apkName = 'Xinyu-LOCK-1.0.0.apk'
    $storePassword = 'env:XINYU_STORE_PASSWORD'
    $keyPassword = 'env:XINYU_KEY_PASSWORD'
} else {
    $keyDir = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'XinyuLock'
    New-Item -Path $keyDir -ItemType Directory -Force | Out-Null
    $KeyStore = Join-Path $keyDir 'qa.keystore'
    $KeyAlias = 'xinyulockqa'
    if (!(Test-Path -LiteralPath $KeyStore)) {
        & "$Jdk/bin/keytool.exe" -genkeypair -noprompt -keystore $KeyStore -storepass android -keypass android -alias $KeyAlias -keyalg RSA -keysize 2048 -validity 3650 -dname 'CN=Xinyu LOCK QA'
        Check-Exit 'keytool'
    }
}

$res = Join-Path $PSScriptRoot 'src/main/res'
$manifest = Join-Path $PSScriptRoot 'src/main/AndroidManifest.xml'
& "$tools/aapt2.exe" compile --dir $res -o "$stage/res.zip"
Check-Exit 'aapt2 compile'
& "$tools/aapt2.exe" link -I $platform --manifest $manifest --version-code 100 --version-name 1.0.0 --min-sdk-version 31 --target-sdk-version 35 -o "$stage/base.apk" "$stage/res.zip"
Check-Exit 'aapt2 link'
$javaFiles = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'src/main/java') -Recurse -File -Filter '*.java' |
    Select-Object -ExpandProperty FullName)
& "$Jdk/bin/javac.exe" --release 8 -encoding UTF-8 -classpath $platform -d $classes $javaFiles
Check-Exit 'javac'
& "$Jdk/bin/jar.exe" cf "$stage/classes.jar" -C $classes .
Check-Exit 'jar'
& "$tools/d8.bat" --min-api 31 --lib $platform --output $dex "$stage/classes.jar"
Check-Exit 'd8'
& "$Jdk/bin/jar.exe" uf "$stage/base.apk" -C $dex classes.dex
Check-Exit 'APK packaging'
& "$tools/zipalign.exe" -f 4 "$stage/base.apk" "$stage/aligned.apk"
Check-Exit 'zipalign'
$apk = Join-Path $output $apkName
& "$tools/apksigner.bat" sign --ks $KeyStore --ks-key-alias $KeyAlias --ks-pass $storePassword --key-pass $keyPassword --out $apk "$stage/aligned.apk"
Check-Exit 'apksigner sign'
& "$tools/apksigner.bat" verify --verbose $apk
Check-Exit 'apksigner verify'
Write-Output $apk
