*** Settings ***
Documentation     Tests for GTS2-OS (firmware/os) on the Renode model.
...               The OS is driven through its developer console on UART4
...               (docs/OS.md) and through the touch and key models.
...               Emulator results say nothing about timing or power on the
...               real watch (docs/GAPS.md).
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Reset Emulation
Test Teardown     Test Teardown
Test Timeout      5 minutes
Resource          ${RENODEKEYWORDS}
Resource          ${CURDIR}/gts2.resource
Library           OperatingSystem
Library           Process
Library           String

*** Variables ***
${OS_ELF}         %{GTS2_OS_FIRMWARE=${CURDIR}/../firmware/os/build/gts2_os.elf}
${HOST_TOOLS}     ${CURDIR}/../firmware/os/tests/host/build
${UART}           sysbus.uart4
${TIMEOUT}        20

*** Keywords ***
Boot OS
    [Arguments]    ${frames}=${EMPTY}
    Create GTS2 Machine
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Set Battery    0x4C00    0xC520
    IF    '${frames}' != '${EMPTY}'
        Execute Command    sysbus.dsi FrameDirectory @${frames}
        Execute Command    sysbus.dsi MaxFrames 2000
    END
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:UI:READY

Go To Screen
    [Documentation]    The UI prints the screen name before the console's OK.
    [Arguments]    ${name}
    Send    ui goto ${name}
    Wait For Line On Uart    GTS2:UI:SCREEN:${name}
    Wait For Line On Uart    GTS2:CON:OK

Set Battery
    [Arguments]    ${soc_raw}    ${vcell_raw}
    Execute Command    sysbus.i2c4.max1726x SetRegister16 0x06 ${soc_raw}
    Execute Command    sysbus.i2c4.max1726x SetRegister16 0x09 ${vcell_raw}

Send
    [Documentation]    The console does not echo, so do not wait for one.
    [Arguments]    ${command}
    Write Line To Uart    ${command}    waitForEcho=false

Console
    [Documentation]    Sends one console command and waits for its OK.
    [Arguments]    ${command}
    Send    ${command}
    Wait For Line On Uart    GTS2:CON:OK

Console Line Should Appear
    [Arguments]    ${command}    ${pattern}
    Send    ${command}
    ${r}=    Wait For Line On Uart    ${pattern}    treatAsRegex=true
    Wait For Line On Uart    GTS2:CON:OK
    RETURN    ${r}

Tap Item
    [Documentation]    Asks the UI where item ${id} is, then taps its centre.
    [Arguments]    ${id}
    Send    ui items
    ${r}=    Wait For Line On Uart    GTS2:UI:ITEM:${id}:(\\d+),(\\d+)    treatAsRegex=true
    ${xy}=    Evaluate    re.search(r'ITEM:[^:]+:(\\d+),(\\d+)', $r.Line).groups()    modules=re
    Tap At    ${xy}[0]    ${xy}[1]

Tap At
    [Arguments]    ${x}    ${y}
    Execute Command    sysbus.i2c2.cyttsp5 Touch ${x} ${y}
    Wait For Line On Uart    GTS2:TOUCH:DOWN ${x},${y}
    Execute Command    sysbus.i2c2.cyttsp5 Release
    Wait For Line On Uart    GTS2:TOUCH:UP

Install App
    [Documentation]    Sends a packaged example app to the console, line by line.
    [Arguments]    ${slot}    ${name}
    ${r}=    Run Process    python3    ${CURDIR}/../tools/gts2_app_pack.py    --install    ${slot}
    ...    ${CURDIR}/../firmware/os/sdk/build/${name}.gapp
    Should Be Equal As Integers    ${r.rc}    0    ${r.stderr}
    @{lines}=    Split To Lines    ${r.stdout}
    ${last}=    Evaluate    $lines.pop()
    FOR    ${line}    IN    @{lines}
        Console    ${line}
    END
    # The result of the last line (INSTALLED or an error) comes before OK.
    Send    ${last}

Press Key
    [Documentation]    Press and release. The release line is not waited for: the
    ...                action of the press may be printed before it.
    Execute Command    sysbus.gpioPortF OnGPIO 10 false
    Wait For Line On Uart    GTS2:KEY:0:DOWN
    Execute Command    sysbus.gpioPortF OnGPIO 10 true

Key Released
    [Documentation]    Wait for the release before the next press (the key is debounced).
    Wait For Line On Uart    GTS2:KEY:0:UP

Frame Should Match Host Rendering
    [Documentation]    Shows ${text} on the text test screen and compares the
    ...                captured frame with LVGL on the host drawing the same line.
    [Arguments]    ${frames}    ${text}    ${name}
    ${hex}=    Evaluate    $text.encode('utf-8').hex()
    Console    ui framelog 1
    Send    ui texthex ${hex}
    Wait For Line On Uart    GTS2:UI:SCREEN:text_test
    Wait For Line On Uart    GTS2:CON:OK
    Wait For Line On Uart    GTS2:UI:FRAME:\\d+    treatAsRegex=true
    ${ref}=    Set Variable    ${OUTPUT DIR}/${name}_host.raw
    ${r}=    Run Process    ${HOST_TOOLS}/render_text    ${text}    ${ref}
    Should Be Equal As Integers    ${r.rc}    0    host renderer failed: ${r.stderr}
    ${c}=    Run Process    python3    ${CURDIR}/../tools/compare_frame.py    ${frames}    ${ref}
    ...    --region    0    180    348    80    --png    ${OUTPUT DIR}/${name}_emulator.png
    Log    ${c.stdout}
    Should Be Equal As Integers    ${c.rc}    0    emulator frame differs from host rendering: ${c.stdout}

*** Test Cases ***
01 OS Boots To The Watch Face
    Boot OS
    Wait For Line On Uart    GTS2:UI:TIME 00:00

02 Display And Touch Are Initialised
    Create GTS2 Machine
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:DISPLAY:INIT rc=0 id=009190
    Wait For Line On Uart    GTS2:OS:TOUCH:INIT rc=0 vendor=04B4

03 No Fault During The First Thirty Seconds
    [Documentation]    The first periodic STATS line comes after 30 s; a fault
    ...                before it would be printed first.
    Boot OS
    ${r}=    Wait For Line On Uart    GTS2:(FAULT|OS:STATS)    treatAsRegex=true    timeout=40
    Should Contain    ${r.Line}    GTS2:OS:STATS

04 Console Answers And Lists Commands
    Boot OS
    Send    help
    Wait For Line On Uart    GTS2:CON:info -
    Wait For Line On Uart    GTS2:CON:OK
    Send    nosuchcommand
    Wait For Line On Uart    GTS2:CON:ERR unknown command nosuchcommand

05 Info Reports The MCU And OS Version
    Boot OS
    Console Line Should Appear    info    GTS2:CON:os=GTS2-OS version=0\\.1\\.0
    Console Line Should Appear    info    GTS2:CON:mcu=0x470

06 Battery Is Read From The Fuel Gauge
    Create GTS2 Machine
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Set Battery    0x4C00    0xC520
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:BATTERY soc=76 mv=3942

06b Battery Change Is Noticed Within Ten Seconds
    Boot OS
    Set Battery    0x3200    0xBB80
    Wait For Line On Uart    GTS2:OS:BATTERY soc=50 mv=3750    timeout=12

07 Clock Can Be Set And The Watch Face Follows
    Boot OS
    Console Line Should Appear    time 2026-12-16 10:08    GTS2:CON:time=2026-12-16 10:08:00 wday=3
    Wait For Line On Uart    GTS2:UI:TIME 10:08

08 Watch Face Changes At The Next Minute
    Boot OS
    Console    time 2026-12-16 10:08:58
    Wait For Line On Uart    GTS2:UI:TIME 10:09    timeout=10

09 Tap Opens The Launcher And Settings
    Boot OS
    Tap Item    watchface
    Wait For Line On Uart    GTS2:UI:SCREEN:launcher
    Tap Item    settings
    Wait For Line On Uart    GTS2:UI:CLICK:settings
    Wait For Line On Uart    GTS2:UI:SCREEN:settings

10 Key Goes Back One Screen
    Boot OS
    Go To Screen    settings
    Press Key
    Wait For Line On Uart    GTS2:UI:SCREEN:launcher
    Key Released
    Press Key
    Wait For Line On Uart    GTS2:UI:SCREEN:watchface

11 Language Switches Between Arabic And English
    Boot OS
    Console Line Should Appear    get language    GTS2:CON:language=0
    Go To Screen    settings
    Tap Item    language
    Wait For Line On Uart    GTS2:SET:language=1
    Wait For Line On Uart    GTS2:UI:SCREEN:settings
    Tap Item    language
    Wait For Line On Uart    GTS2:SET:language=0

12 Developer Mode Shows The Developer App
    Boot OS
    Go To Screen    launcher
    Send    ui items
    Wait For Line On Uart    GTS2:UI:ITEM:settings:
    Run Keyword And Expect Error    *    Wait For Line On Uart    GTS2:UI:ITEM:developer:    timeout=1
    Go To Screen    settings
    Tap Item    dev_mode
    Wait For Line On Uart    GTS2:SET:dev_mode=1
    Go To Screen    launcher
    Send    ui items
    Wait For Line On Uart    GTS2:UI:ITEM:developer:

13 Settings Reject Values Outside Their Limits
    Boot OS
    Console Line Should Appear    set brightness 999    GTS2:CON:brightness=255
    Console Line Should Appear    set screen_timeout 1    GTS2:CON:screen_timeout=5
    Send    set nosuch 1
    Wait For Line On Uart    GTS2:CON:ERR unknown setting

14 Screen Turns Off After The Timeout And The Key Wakes It
    Boot OS
    Console    set screen_timeout 5
    Wait For Line On Uart    GTS2:OS:DISPLAY:OFF    timeout=10
    Press Key
    Wait For Line On Uart    GTS2:UI:SCREEN:watchface
    Wait For Line On Uart    GTS2:OS:DISPLAY:ON rc=0

15 A Touch Wakes The Screen Without Clicking
    Boot OS
    Console    set screen_timeout 5
    Wait For Line On Uart    GTS2:OS:DISPLAY:OFF    timeout=10
    Execute Command    sysbus.i2c2.cyttsp5 Touch 174 221
    Wait For Line On Uart    GTS2:OS:DISPLAY:ON rc=0
    Execute Command    sysbus.i2c2.cyttsp5 Release
    Run Keyword And Expect Error    *    Wait For Line On Uart    GTS2:UI:SCREEN:launcher    timeout=2

16 Idle Watch Face Lets The CPU Sleep
    [Documentation]    With nothing to do, the CPU should be idle nearly all the
    ...                time and wake rarely (tickless idle, TE masked, interrupt
    ...                driven input). The periodic STATS line covers 30 s of
    ...                emulated time; the second one is measured (the first
    ...                window includes the boot).
    Boot OS
    Console    set screen_timeout 120
    Wait For Line On Uart    GTS2:OS:STATS    timeout=40
    ${r}=    Wait For Line On Uart    GTS2:OS:STATS    timeout=40
    ${v}=    Evaluate    dict(re.findall(r'(\\w+)=(\\d+)', $r.Line))    modules=re
    Log    ${r.Line}
    Should Be True    int($v['window']) >= 29000
    Should Be True    int($v['load']) < 2    CPU load ${v['load']} % while idle
    Should Be True    int($v['sleeps']) < 30    ${v['sleeps']} wake-ups in 30 s while idle

17 Display Off Lets The CPU Sleep Longer
    [Documentation]    With the panel off the system task polls every 60 s; what is
    ...                left are the watchdog ping (10 s) and timer wraps.
    Boot OS
    Console    set screen_timeout 5
    Wait For Line On Uart    GTS2:OS:DISPLAY:OFF    timeout=10
    Wait For Line On Uart    GTS2:OS:STATS    timeout=40
    ${r}=    Wait For Line On Uart    GTS2:OS:STATS    timeout=40
    ${v}=    Evaluate    dict(re.findall(r'(\\w+)=(\\d+)', $r.Line))    modules=re
    Log    ${r.Line}
    Should Be True    int($v['window']) >= 29000
    Should Be True    int($v['load']) < 1    CPU load ${v['load']} % with the display off
    Should Be True    int($v['sleeps']) < 20    ${v['sleeps']} wake-ups in 30 s with the display off

18 Arabic Text Matches The Host Rendering Pixel For Pixel
    ${frames}=    Evaluate    tempfile.mkdtemp(prefix='gts2_os_frames_')    modules=tempfile
    Boot OS    ${frames}
    Frame Should Match Host Rendering    ${frames}    مرحبا بالعالم    arabic_hello

19 Mixed Arabic, Digits And Latin Match The Host Rendering
    ${frames}=    Evaluate    tempfile.mkdtemp(prefix='gts2_os_frames_')    modules=tempfile
    Boot OS    ${frames}
    Frame Should Match Host Rendering    ${frames}    البطارية 76% GTS2    arabic_mixed

20 English Text Matches The Host Rendering
    ${frames}=    Evaluate    tempfile.mkdtemp(prefix='gts2_os_frames_')    modules=tempfile
    Boot OS    ${frames}
    Frame Should Match Host Rendering    ${frames}    Battery 76% Settings    latin

21 Tasks And Memory Are Reported
    Boot OS
    Console Line Should Appear    ps    GTS2:CON:ui [XRBS] 2 \\d+ \\d+
    Console Line Should Appear    stats    GTS2:CON:heap_free=\\d+ heap_min=\\d+ heap_total=98304

22 Crash Is Recorded With File, Line And Task
    Boot OS
    Send    crash test
    Wait For Line On Uart    GTS2:CON:ERR developer mode is off
    Console    set dev_mode 1
    Send    crash test
    Wait For Line On Uart    GTS2:FAULT:ASSERT console.c:\\d+ task=console    treatAsRegex=true

23 Sensors Stay Powered Down Until Asked
    Boot OS
    Console Line Should Appear    sensors    GTS2:CON:seq=0 clients=0
    ${v}=    Execute Command    sysbus.i2c1.lsm6dso GetRegister 0x10
    Should Be Equal As Integers    ${v.strip()}    0    LSM6DSO accelerometer is not powered down

24 Motion, Pressure And Magnetometer Values Are Converted With Datasheet Scales
    [Documentation]    Register values set in the chip models; expected numbers from
    ...                the datasheet sensitivities (0.122 mg, 17.5 mdps, 256 LSB/degC,
    ...                4096 LSB/hPa, 0.15 uT per LSB). 0x3F5300 / 4096 = 1013.1875 hPa.
    Boot OS
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x1E 0x07
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x20 0x00
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x21 0x01
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x22 0x64
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x23 0x00
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x28 0x00
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x29 0x02
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x2C 0x00
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x2D 0xF8
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x27 0x03
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x28 0x00
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x29 0x53
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x2A 0x3F
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x2B 0x2E
    Execute Command    sysbus.i2c2.lps27hhw SetRegister 0x2C 0x09
    Execute Command    sysbus.i2c2.ak09918 SetRegister 0x10 0x01
    Execute Command    sysbus.i2c2.ak09918 SetRegister 0x11 0x64
    Execute Command    sysbus.i2c2.ak09918 SetRegister 0x12 0x00
    Send    sensors on
    Wait For Line On Uart    GTS2:SENSORS:ON err=0
    Send    sensors wait
    Wait For Line On Uart    GTS2:CON:imu=1 accel_mg=62,0,-249 gyro_mdps=1750,0,0 temp_cdeg=2600
    Wait For Line On Uart    GTS2:CON:baro=1 pressure_pa_x10=1013187 temp_cdeg=2350
    Wait For Line On Uart    GTS2:CON:mag=1 mag_nt=15000,0,0
    ${v}=    Execute Command    sysbus.i2c1.lsm6dso GetRegister 0x10
    Should Be Equal As Integers    ${v.strip()}    0x38    CTRL1_XL: 52 Hz, +-4 g expected
    Send    sensors off
    Wait For Line On Uart    GTS2:SENSORS:OFF err=0

25 Sensor Data Not Ready Is Not Reported As A Reading
    Boot OS
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x1E 0x00
    Console    sensors on
    Send    sensors wait
    Wait For Line On Uart    GTS2:CON:imu=0

26 Sensors Screen Powers The Sensors While Shown
    Boot OS
    Send    ui goto sensors
    Wait For Line On Uart    GTS2:SENSORS:ON err=0
    Press Key
    Wait For Line On Uart    GTS2:SENSORS:OFF err=0

27 eMMC Region Is Found And Formatted On First Boot
    Create GTS2 Machine
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:STORAGE:READY sectors=7634944 base=7372800 formatted

28 Settings Survive A Power Cycle
    ${img}=    Evaluate    tempfile.mktemp(prefix='gts2_emmc_', suffix='.img')    modules=tempfile
    Boot OS
    Console    set language 1
    Console    set screen_timeout 30
    Execute Command    sysbus.sdmmc1 SaveImage @${img}
    Reset Emulation
    Create GTS2 Machine
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:STORAGE:READY sectors=7634944 base=7372800 found
    Wait For Line On Uart    GTS2:OS:SETTINGS:LOADED seq=2
    Wait For Line On Uart    GTS2:OS:UI:READY
    Console Line Should Appear    get language    GTS2:CON:language=1
    Console Line Should Appear    get screen_timeout    GTS2:CON:screen_timeout=30

29 A Torn Settings Write Falls Back To The Previous Copy
    [Documentation]    Two saves fill copies A (seq 1) and B (seq 2). Copy B is then
    ...                damaged in the image, as a power cut in the middle of its
    ...                write would leave it: the next boot must load copy A.
    ${img}=    Evaluate    tempfile.mktemp(prefix='gts2_emmc_', suffix='.img')    modules=tempfile
    Boot OS
    Console    set language 1
    Console    set screen_timeout 30
    Execute Command    sysbus.sdmmc1 SaveImage @${img}
    Evaluate    (lambda f: (f.seek((7372800 + 17) * 512 + 40), f.write(b'\\xff' * 16), f.close()))(open($img, 'r+b'))
    Reset Emulation
    Create GTS2 Machine
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:SETTINGS:LOADED seq=1
    Wait For Line On Uart    GTS2:OS:UI:READY
    Console Line Should Appear    get language    GTS2:CON:language=1
    Console Line Should Appear    get screen_timeout    GTS2:CON:screen_timeout=15

30 A Crash Is Kept On The eMMC Across A Power Cycle
    ${img}=    Evaluate    tempfile.mktemp(prefix='gts2_emmc_', suffix='.img')    modules=tempfile
    Boot OS
    Console    set dev_mode 1
    Send    crash test
    Wait For Line On Uart    GTS2:FAULT:ASSERT
    Execute Command    sysbus.sdmmc1 SaveImage @${img}
    Reset Emulation
    Create GTS2 Machine
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Execute Command    sysbus LoadELF @${OS_ELF}
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation
    Wait For Line On Uart    GTS2:OS:UI:READY
    Console Line Should Appear    crashlog    GTS2:CON:#0 ASSERT file=console.c line=\\d+ task=console

31 Bluetooth Controller Is Brought Up And Advertises
    [Documentation]    Bring-up finishes before the UI is ready, so its log lines
    ...                are gone by then; the console reports the state.
    Boot OS
    Console Line Should Appear    bt    GTS2:CON:state=advertising addr=[0-9A-F:]+ hci=9 manufacturer=0131
    ${ops}=    Execute Command    sysbus.cyw43012_bt Opcodes
    Should Contain    ${ops}    0C03    HCI_Reset was not sent
    Should Contain    ${ops}    200A    LE_Set_Advertising_Enable was not sent
    Send    bt off
    Wait For Line On Uart    GTS2:BT:ready
    Console Line Should Appear    get bluetooth    GTS2:CON:bluetooth=0

32 Developer Screens Open And Report
    Boot OS
    Console    set dev_mode 1
    Go To Screen    developer
    Tap Item    dev_monitor
    Wait For Line On Uart    GTS2:UI:SCREEN:dev_monitor
    Wait For Line On Uart    GTS2:DEV:MONITOR load=\\d+ sleeps=\\d+ heap=\\d+ lvfree=\\d+    treatAsRegex=true
    Press Key
    Wait For Line On Uart    GTS2:UI:SCREEN:developer
    Key Released
    Tap Item    dev_display
    Wait For Line On Uart    GTS2:DEV:PATTERN:red
    Tap Item    pattern
    Wait For Line On Uart    GTS2:DEV:PATTERN:green
    Press Key
    Key Released
    Tap Item    dev_touch
    Wait For Line On Uart    GTS2:UI:SCREEN:dev_touch
    Execute Command    sysbus.i2c2.cyttsp5 Touch 100 300
    Wait For Line On Uart    GTS2:DEV:TOUCH 100,300
    Execute Command    sysbus.i2c2.cyttsp5 Release
    Wait For Line On Uart    GTS2:TOUCH:UP
    Press Key
    Key Released
    Tap Item    dev_logs
    Wait For Line On Uart    GTS2:UI:SCREEN:dev_logs
    Press Key
    Key Released
    Tap Item    dev_sysinfo
    Wait For Line On Uart    GTS2:UI:SCREEN:dev_sysinfo

33 An Installed App Runs In The Sandbox
    Boot OS
    Console    set dev_mode 1
    Install App    0    counter
    Wait For Line On Uart    GTS2:APP:INSTALLED slot=0 name=Counter perms=0
    Send    app run 0
    Wait For Line On Uart    GTS2:APP:STARTED Counter
    Tap Item    app_btn2
    Wait For Line On Uart    GTS2:APP:LOG Counter: count=1
    Tap Item    app_btn2
    Wait For Line On Uart    GTS2:APP:LOG Counter: count=2
    Tap Item    app_btn3
    Wait For Line On Uart    GTS2:APP:LOG Counter: count=0

34 An App Must Be Granted Its Permissions First
    Boot OS
    Console    set dev_mode 1
    Install App    1    level
    Wait For Line On Uart    GTS2:APP:INSTALLED slot=1 name=Level perms=1
    Send    app run 1
    Wait For Line On Uart    GTS2:APP:CONSENT Level perms=1
    Tap Item    deny
    Wait For Line On Uart    GTS2:APP:DENIED Level
    Send    app run 1
    Wait For Line On Uart    GTS2:APP:CONSENT Level perms=1
    Tap Item    allow
    Wait For Line On Uart    GTS2:APP:GRANT slot=1 perms=1
    Wait For Line On Uart    GTS2:APP:STARTED Level
    Wait For Line On Uart    GTS2:SENSORS:ON err=0
    Wait For Line On Uart    GTS2:APP:LOG Level: X -?\\d+ mg    treatAsRegex=true

35 The Sandbox Stops A Runaway App And A Missing Permission
    Boot OS
    Console    set dev_mode 1
    Install App    2    spin
    Send    app run 2
    Wait For Line On Uart    GTS2:APP:STARTED Spin
    Tap Item    app_btn0
    Wait For Line On Uart    GTS2:APP:STOP Spin:
    Console    ui goto watchface
    Send    app run 2
    Wait For Line On Uart    GTS2:APP:STARTED Spin
    Tap Item    app_btn1
    Wait For Line On Uart    GTS2:APP:STOP Spin: permission denied
    Run Keyword And Expect Error    *    Wait For Line On Uart    GTS2:FAULT    timeout=2

36 Apps Cannot Be Installed Without Developer Mode Or With A Bad Package
    Boot OS
    Send    app install 0 100
    Wait For Line On Uart    GTS2:CON:ERR developer mode is off
    Console    set dev_mode 1
    Console    app install 0 100
    Console    app data 4754533241505031400000000000000010000000FFFFFFFF
    Send    app data 00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
    Wait For Line On Uart    GTS2:CON:OK
    Send    app end
    Wait For Line On Uart    GTS2:CON:ERR
