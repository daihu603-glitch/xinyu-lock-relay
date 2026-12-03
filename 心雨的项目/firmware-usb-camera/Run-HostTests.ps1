$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$out = Join-Path (Split-Path -Parent $root) '.build/firmware-host-tests'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$includes = @("-I$root/tests/host/include", "-I$root/main/inc")
$common = @('-std=c11', '-Wall', '-Wextra', '-Wno-unused-parameter')
$cases = @(
    @{ Name='app_fsm'; Files=@('tests/host/test_app_fsm.c') },
    @{ Name='camera_fsm'; Files=@('tests/host/test_camera_fsm.c'); Flags=@('-DCONFIG_LOCK_USB_CAMERA=1') },
    @{ Name='camera_preview'; Files=@('tests/host/test_camera_preview.c'); Flags=@('-DCONFIG_LOCK_USB_CAMERA=1') },
    @{ Name='fm225'; Files=@('tests/host/test_fm225.c', 'main/src/fm225.c') },
    @{ Name='finger_touch'; Files=@('tests/host/test_finger_touch.c','main/src/lock_diag.c') },
    @{ Name='door_contact'; Files=@('tests/host/test_door_sensor.c'); Flags=@('-DCONFIG_LOCK_DOOR_SENSOR=1','-DCONFIG_LOCK_DOOR_GPIO=4','-DCONFIG_LOCK_DOOR_CLOSED_LEVEL=0') },
    @{ Name='cloud_notifications'; Files=@('tests/host/test_cloud_notifications.c', 'tests/host/cloud_stubs.c'); Flags=@('-Wno-sign-compare', '-Wno-address') },
    @{ Name='camera_geometry'; Files=@('tests/host/test_camera_geometry.c') }
)
foreach ($case in $cases) {
    $exe = Join-Path $out ($case.Name + '.exe')
    $sources = @($case.Files | ForEach-Object { Join-Path $root $_ })
    & gcc @common @includes @($case.Flags) @sources -o $exe
    if ($LASTEXITCODE -ne 0) { throw "Compilation failed: $($case.Name)" }
    & $exe
    if ($LASTEXITCODE -ne 0) { throw "Test failed: $($case.Name)" }
}
