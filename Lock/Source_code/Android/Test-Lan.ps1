param([string]$Jdk = $env:JAVA_HOME)
$ErrorActionPreference = 'Stop'
if (!$Jdk) { throw 'Supply -Jdk or set JAVA_HOME.' }
$classes = Join-Path $PSScriptRoot 'build/lan-tests'
New-Item -ItemType Directory -Path $classes -Force | Out-Null
$src = Join-Path $PSScriptRoot 'src/main/java/cn/xinyu/lock'
$test = Join-Path $PSScriptRoot 'tests/cn/xinyu/lock/LanTransactionTest.java'
& "$Jdk/bin/javac.exe" --release 8 -encoding UTF-8 -d $classes "$src/Protocol.java" "$src/LanTransaction.java" $test
if ($LASTEXITCODE -ne 0) { throw 'LAN test compilation failed.' }
& "$Jdk/bin/java.exe" -cp $classes cn.xinyu.lock.LanTransactionTest
if ($LASTEXITCODE -ne 0) { throw 'LAN tests failed.' }
