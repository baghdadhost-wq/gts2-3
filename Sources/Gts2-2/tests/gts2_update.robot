*** Settings ***
Documentation     Update and recovery: gts2-boot (firmware/boot) with signed GTS2-OS
...               images (firmware/os, make test-images), on the Renode model.
...               Power cuts are modelled with a machine reset: flash and eMMC keep
...               their contents, as on the watch. Everything here runs in the
...               emulator only; nothing was tried on a watch (docs/UPDATE.md).
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Reset Emulation
Test Teardown     Test Teardown
Test Timeout      5 minutes
Resource          ${RENODEKEYWORDS}
Resource          ${CURDIR}/gts2.resource
Library           OperatingSystem
Library           Process

*** Variables ***
${ROOT}           ${CURDIR}/..
${BOOT}           ${ROOT}/firmware/boot/build/gts2_boot.elf
${V1}             ${ROOT}/firmware/os/build/test/v1/gts2_os.gimg
${V2}             ${ROOT}/firmware/os/build/test/v2/gts2_os.gimg
${V3HANG}         ${ROOT}/firmware/os/build/test/v3hang/gts2_os.gimg
${UART}           sysbus.uart4
${TIMEOUT}        30
${STAGING}        2048
${BACKUP}         10240

*** Keywords ***
New eMMC
    [Documentation]    A blank, sparse 3728 MB eMMC image (the model's capacity).
    ${img}=    Evaluate    tempfile.mktemp(prefix='gts2_upd_', suffix='.img')    modules=tempfile
    Evaluate    open($img, 'wb').truncate(3728 * 1024 * 1024)
    RETURN    ${img}

Put In Slot
    [Arguments]    ${img}    ${sector}    ${file}
    ${r}=    Run Process    python3    ${ROOT}/tools/emmc_region.py    put    ${img}    ${sector}    ${file}
    Should Be Equal As Integers    ${r.rc}    0    ${r.stderr}

Corrupt In Slot
    [Arguments]    ${img}    ${sector}    ${offset}
    ${r}=    Run Process    python3    ${ROOT}/tools/emmc_region.py    corrupt    ${img}    ${sector}    ${offset}
    Should Be Equal As Integers    ${r.rc}    0    ${r.stderr}

Size Of
    [Arguments]    ${file}
    ${n}=    Get File Size    ${file}
    RETURN    ${n}

Start Watch
    [Documentation]    gts2-boot + OS image ${os} in flash, eMMC from ${img}.
    [Arguments]    ${img}    ${os}=${V1}
    Execute Command    $boot=@${BOOT}
    Execute Command    $os=@${os}
    Execute Command    include @${ROOT}/emulator/scripts/gts2_loader.resc
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Create Terminal Tester    ${UART}    timeout=${TIMEOUT}
    Start Emulation

Send
    [Arguments]    ${command}
    Write Line To Uart    ${command}    waitForEcho=false

Console
    [Arguments]    ${command}
    Send    ${command}
    Wait For Line On Uart    GTS2:CON:OK

OS Ready
    Wait For Line On Uart    GTS2:OS:UI:READY

Stage
    [Documentation]    Puts ${file} in the staging slot of a running watch: written
    ...                into the eMMC image while the machine is paused, then
    ...                checked and accepted by the OS ("update apply").
    [Arguments]    ${img}    ${file}
    Execute Command    pause
    Execute Command    sysbus.sdmmc1 SaveImage @${img}
    Put In Slot    ${img}    ${STAGING}    ${file}
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Execute Command    start
    ${n}=    Size Of    ${file}
    Console    set dev_mode 1
    Send    update apply ${n}

Power Cut
    [Documentation]    Machine reset at once: flash and eMMC keep their contents.
    Execute Command    pause
    Execute Command    machine Reset
    Execute Command    sysbus.cpu VectorTableOffset 0x08011000
    Execute Command    start

Status Should Contain
    [Arguments]    ${pattern}
    Send    update status
    Wait For Line On Uart    ${pattern}    treatAsRegex=true
    Wait For Line On Uart    GTS2:CON:OK

*** Test Cases ***
01 Loader Starts The Installed OS
    ${img}=    New eMMC
    Start Watch    ${img}
    Wait For Line On Uart    GTS2:BOOT:LOADER gts2-boot
    Wait For Line On Uart    GTS2:BOOT:JOURNAL state=0
    Wait For Line On Uart    GTS2:BOOT:START version=1
    OS Ready
    Status Should Contain    GTS2:CON:running=.* version=1 .* slot=1

02 A Newer Signed Image Is Installed And Confirmed
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=2
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:JOURNAL state=1
    Wait For Line On Uart    GTS2:BOOT:BACKUP saving the running image
    Wait For Line On Uart    GTS2:BOOT:INSTALL
    Wait For Line On Uart    GTS2:BOOT:TRIAL attempt=1
    Wait For Line On Uart    GTS2:BOOT:START version=2
    OS Ready
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2
    Status Should Contain    GTS2:CON:journal=1 state=idle attempts=0 last=updated
    Status Should Contain    GTS2:CON:staged=2/\\d+ backup=1/\\d+

03 The OS Refuses A Tampered Image
    ${img}=    New eMMC
    ${bad}=    Evaluate    tempfile.mktemp(suffix='.gimg')    modules=tempfile
    Copy File    ${V2}    ${bad}
    Evaluate    (lambda f: (f.seek(0x10000), f.write(b'\\x00\\x01\\x02\\x03'), f.close()))(open($bad, 'r+b'))
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${bad}
    Wait For Line On Uart    GTS2:UPDATE:REJECTED bad (crc|signature)    treatAsRegex=true
    Status Should Contain    GTS2:CON:journal=\\d state=idle

04 The OS Refuses An Older Image
    ${img}=    New eMMC
    Start Watch    ${img}    ${V2}
    OS Ready
    Stage    ${img}    ${V1}
    Wait For Line On Uart    GTS2:UPDATE:REJECTED version 1 is not newer than 2

05 An Image Signed With Another Key Is Refused
    ${img}=    New eMMC
    # Signed with a fresh key by "make test-images".
    ${other}=    Set Variable    ${ROOT}/firmware/os/build/test/otherkey/gts2_os.gimg
    File Should Exist    ${other}
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${other}
    Wait For Line On Uart    GTS2:UPDATE:REJECTED bad signature

06 The Loader Checks Again: Staging Damaged After The OS Accepted It
    [Documentation]    The image is accepted, then damaged on the eMMC before the
    ...                reboot. The loader must refuse it and start the old image.
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=2
    Execute Command    pause
    Execute Command    sysbus.sdmmc1 SaveImage @${img}
    Corrupt In Slot    ${img}    ${STAGING}    0x20000
    Execute Command    sysbus.sdmmc1 LoadImage @${img}
    Execute Command    start
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:REJECTED bad (crc|signature)    treatAsRegex=true
    Wait For Line On Uart    GTS2:BOOT:START version=1
    OS Ready
    Status Should Contain    GTS2:CON:journal=1 state=idle attempts=0 last=rejected

07 Power Cut While The New Image Is Programmed
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=2
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:PROGRAM offset=131072
    Power Cut
    Wait For Line On Uart    GTS2:BOOT:JOURNAL state=2
    Wait For Line On Uart    GTS2:BOOT:INSTALL
    Wait For Line On Uart    GTS2:BOOT:START version=2
    OS Ready
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2

08 Power Cut While The Running Image Is Backed Up
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=2
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:BACKUP saving the running image
    Power Cut
    Wait For Line On Uart    GTS2:BOOT:START version=2
    OS Ready
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2
    Status Should Contain    GTS2:CON:staged=2/\\d+ backup=1/\\d+

09 Power Cut Right After The Trial Boot Started
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=2
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:START version=2
    Power Cut
    Wait For Line On Uart    GTS2:BOOT:TRIAL attempt=2
    Wait For Line On Uart    GTS2:BOOT:START version=2
    OS Ready
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2

10 An Image That Never Confirms Is Rolled Back
    [Documentation]    Build 3 hangs at boot without feeding the watchdog. After
    ...                three trial boots the loader restores build 1.
    ${img}=    New eMMC
    Execute Command    emulation SetGlobalAdvanceImmediately true
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V3HANG}
    Wait For Line On Uart    GTS2:UPDATE:STAGED version=3
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:TRIAL attempt=1
    Wait For Line On Uart    GTS2:OS:TEST_HANG
    Wait For Line On Uart    GTS2:BOOT:TRIAL attempt=2    timeout=60
    Wait For Line On Uart    GTS2:BOOT:TRIAL attempt=3    timeout=60
    Wait For Line On Uart    GTS2:BOOT:ROLLBACK the new image never confirmed    timeout=60
    Wait For Line On Uart    GTS2:BOOT:START version=1
    OS Ready
    Status Should Contain    GTS2:CON:journal=1 state=idle attempts=0 last=rolled_back

11 The User Can Go Back To The Previous Version And Forward Again
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Send    reboot
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2
    Console    update rollback
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:ROLLBACK installing the backup image
    Wait For Line On Uart    GTS2:BOOT:START version=1
    OS Ready
    Status Should Contain    GTS2:CON:journal=1 state=idle attempts=0 last=user_rollback
    Status Should Contain    GTS2:CON:staged=2/\\d+ backup=1/\\d+
    ${n}=    Size Of    ${V2}
    Console    update apply ${n}
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:START version=2
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2

12 A Damaged OS In Flash Is Restored From The Backup
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Stage    ${img}    ${V2}
    Send    reboot
    Wait For Line On Uart    GTS2:UPDATE:CONFIRMED version=2
    Execute Command    pause
    Execute Command    sysbus WriteDoubleWord 0x08040000 0x00000000
    Execute Command    start
    Send    reboot
    Wait For Line On Uart    GTS2:BOOT:DAMAGED
    Wait For Line On Uart    GTS2:BOOT:START version=1
    OS Ready
    Status Should Contain    GTS2:CON:journal=1 state=idle attempts=0 last=recovered

13 With No Valid Image The Loader Waits In Recovery
    ${img}=    New eMMC
    Start Watch    ${img}
    Execute Command    pause
    Execute Command    sysbus WriteDoubleWord 0x08040000 0x00000000
    Execute Command    machine Reset
    Execute Command    sysbus.cpu VectorTableOffset 0x08011000
    Execute Command    start
    Wait For Line On Uart    GTS2:BOOT:DAMAGED
    Wait For Line On Uart    GTS2:BOOT:RECOVERY no valid OS image
    Run Keyword And Expect Error    *    Wait For Line On Uart    GTS2:BOOT:START    timeout=3

14 A Broken Upload Is Refused
    ${img}=    New eMMC
    Start Watch    ${img}
    OS Ready
    Console    set dev_mode 1
    Console    update begin 2048
    Console    update data 00112233445566778899AABBCCDDEEFF
    Send    update end
    Wait For Line On Uart    GTS2:CON:ERR size mismatch
    Console    update begin 1024
    FOR    ${i}    IN RANGE    16
        Console    update data 00000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
    END
    Send    update end
    Wait For Line On Uart    GTS2:UPDATE:REJECTED bad magic
