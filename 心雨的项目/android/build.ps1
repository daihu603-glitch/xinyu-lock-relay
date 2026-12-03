param(
    [string]$Sdk = 'D:\Android-SDK',
    [string]$Jdk = 'D:\AndroidStudioNew\jbr',
    [switch]$BuildVerification
)
$ErrorActionPreference = 'Stop'

function Run([string]$Executable, [string[]]$CommandArgs) {
    & $Executable @CommandArgs
    if ($LASTEXITCODE -ne 0) { throw "$Executable failed with exit code $LASTEXITCODE" }
}

function BuildApk([string]$Name, [string]$Manifest, [string[]]$Sources, [string[]]$Resources) {
    $stage = "$build\$Name"
    New-Item -ItemType Directory -Force "$stage\classes", "$stage\dex" | Out-Null
    Run "$tools\aapt2.exe" (@('link', '--manifest', $Manifest, '-I', $platform, '-o', "$stage\unsigned.apk") + $Resources)
    Run "$Jdk\bin\javac.exe" (@('--release', '11', '-encoding', 'UTF-8', '-classpath', $platform,
        '-d', "$stage\classes") + $Sources)
    $classes = @(Get-ChildItem "$stage\classes" -Recurse -Filter '*.class' | ForEach-Object {
        [IO.Path]::GetRelativePath($PSScriptRoot, $_.FullName)
    })
    Run "$tools\d8.bat" (@('--release', '--min-api', '26', '--lib', $platform, '--output', "$stage\dex") + $classes)
    Push-Location "$stage\dex"
    try { Run "$tools\aapt.exe" @('add', '..\unsigned.apk', 'classes.dex') }
    finally { Pop-Location }
    Run "$tools\zipalign.exe" @('-f', '4', "$stage\unsigned.apk", "$stage\aligned.apk")
    Run "$tools\apksigner.bat" @('sign', '--ks', $key, '--ks-key-alias', 'senyu', '--ks-pass', "file:$passwordFile",
        '--out', "$build\$Name.apk", "$stage\aligned.apk")
}

Push-Location $PSScriptRoot
try {
    $tools = Join-Path $Sdk 'build-tools\35.0.0'
    $platform = Join-Path $Sdk 'platforms\android-35\android.jar'
    $env:JAVA_HOME = $Jdk
    $build = '..\.build'
    $output = '..\交付'
    New-Item -ItemType Directory -Force $build, "$build\signing", $output | Out-Null

    $key = "$build\signing\senyu.p12"
    $passwordFile = "$build\signing\password.txt"
    if (!(Test-Path -LiteralPath $key)) {
        if (!(Test-Path -LiteralPath $passwordFile)) {
            $random = [IO.Path]::GetRandomFileName() + [IO.Path]::GetRandomFileName() + [IO.Path]::GetRandomFileName()
            Set-Content -LiteralPath $passwordFile -Value $random -Encoding Ascii
        }
        Run "$Jdk\bin\keytool.exe" @('-genkeypair', '-noprompt', '-keystore', $key, '-storetype', 'PKCS12',
            '-storepass:file', $passwordFile, '-alias', 'senyu', '-keyalg', 'RSA', '-keysize', '3072',
            '-validity', '10000', '-dname', 'CN=Senyu Android')
    }
    Run "$tools\aapt2.exe" @('compile', '--dir', 'res', '-o', "$build\resources.zip")
    $sources = @(Get-ChildItem 'src' -Recurse -Filter '*.java' | ForEach-Object {
        [IO.Path]::GetRelativePath($PSScriptRoot, $_.FullName)
    })
    BuildApk 'senyu' 'AndroidManifest.xml' $sources @('-A', 'assets', "$build\resources.zip")
    $apk = "$build\senyu.apk"
    Run "$tools\apksigner.bat" @('verify', '--verbose', '--print-certs', $apk)
    Copy-Item -LiteralPath $apk -Destination "$output\森屿-1.0.0.apk" -Force
    Get-FileHash -Algorithm SHA256 -LiteralPath "$output\森屿-1.0.0.apk"
    if ($BuildVerification) {
        BuildApk 'verification' 'verification\AndroidManifest.xml' @('verification\FlowChecks.java') @()
    }
}
finally { Pop-Location }
