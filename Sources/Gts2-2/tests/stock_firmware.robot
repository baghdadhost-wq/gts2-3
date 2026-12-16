*** Settings ***
Documentation     Boots the STOCK Huami firmware 4.4.1.1 on the model.
...               Run tools/prepare_stock.py first; the suite is skipped
...               when build/stock/ is missing.
...               The checks read the firmware's own log, which it keeps
...               as text in SRAM ("[time][task]message").
...               Side outputs in Renode's working directory:
...               gts2_dsi_dcs.log (every DSI packet) and gts2_octospi.log.
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Reset Emulation
Test Teardown     Test Teardown
Resource          ${RENODEKEYWORDS}
Resource          ${CURDIR}/gts2.resource
Library           OperatingSystem

*** Variables ***
${STOCK_DIR}      ${CURDIR}/../build/stock
${STOCK_SCRIPT}   ${CURDIR}/../emulator/scripts/stock.resc
${RAM_DUMP}       ${TEMPDIR}/gts2_stock_sram.bin

*** Keywords ***
Boot Stock Firmware
    ${present}=    Run Keyword And Return Status    File Should Exist    ${STOCK_DIR}/emmc.img
    Skip If    not ${present}    Stock firmware not prepared (run tools/prepare_stock.py)
    Execute Command    include @${STOCK_SCRIPT}

Run Stock Firmware For
    [Arguments]    ${time}
    Boot Stock Firmware
    Execute Command    emulation RunFor "${time}"
    ${pc}=    Current PC
    ${pc_hex}=    Convert To Hex    ${pc}    prefix=0x
    Log To Console    \nStock firmware PC after ${time}: ${pc_hex}

Firmware Log
    [Documentation]    Returns the firmware's SRAM log as text.
    Execute Command    sysbus.sram DumpBinary @${RAM_DUMP}
    ${text}=    Evaluate    open(r'''${RAM_DUMP}''', 'rb').read().decode('latin-1')
    RETURN    ${text}

Tap
    [Arguments]    ${x}    ${y}
    Execute Command    sysbus.i2c2.cyttsp5 Touch ${x} ${y}
    Execute Command    emulation RunFor "00:00:00.12"
    Execute Command    sysbus.i2c2.cyttsp5 Release

Log Should Contain
    [Arguments]    ${log}    ${needle}
    Should Contain    ${log}    ${needle}    Stock firmware log does not contain: ${needle}

Log Should Not Contain
    [Arguments]    ${log}    ${needle}
    Should Not Contain    ${log}    ${needle}    Stock firmware log unexpectedly contains: ${needle}

*** Test Cases ***
Stock Firmware Boot Milestones
    [Documentation]    One 12 s boot, then every milestone is checked (each failure is
    ...                reported separately). Panic handler 0x080F6264 records
    ...                (name, line) at 0x200118FC; the HCI model counts commands
    ...                at 0x5FFF0000.
    Run Stock Firmware For    00:00:12
    ${name}=    Read Word    0x200118FC
    ${line}=    Read Word    0x20011900
    Run Keyword And Continue On Failure    Should Be Equal As Integers    ${name}    0
    ...    Stock firmware panicked (string at ${name}, line ${line})
    Run Keyword And Continue On Failure    CPU Should Not Be Parked In Fault Handlers    0x08011000
    ${hci}=    Read Word    0x5FFF0000
    Run Keyword And Continue On Failure    Should Be True    ${hci} > 10
    ...    Only ${hci} HCI commands reached the CYW43012 model
    ${refreshes}=    Execute Command    sysbus.dsi Refreshes
    Run Keyword And Continue On Failure    Should Be True    int('${refreshes.strip()}', 0) > 1
    ...    The display was refreshed ${refreshes.strip()} times (end-of-refresh handshake broken?)
    ${dispon}=    Execute Command    sysbus.dsi DisplayOnCount
    Run Keyword And Continue On Failure    Should Be True    int('${dispon.strip()}', 0) > 0
    ...    The firmware never sent DISPON (0x29)
    ${lit}=    Evaluate    max([sum(1 for b in open(f, 'rb').read()[44:] if b) for f in glob.glob('${CURDIR}/../build/stock/frames/*.raw')] or [0])    modules=glob
    Run Keyword And Continue On Failure    Should Be True    ${lit} > 1000
    ...    No captured frame has visible content (largest has ${lit} non-zero bytes)
    # Out-of-box flow: (wake the screen if it timed out, then) tap
    # "English" in the language list; the firmware switches to English and
    # shows the pairing screen.
    Tap    165    152
    Execute Command    emulation RunFor "00:00:01.5"
    Tap    165    152
    Execute Command    emulation RunFor "00:00:02.5"
    ${log}=    Firmware Log
    FOR    ${needle}    IN
    ...    get_fs_version magic 0dbdfeeb
    ...    f_mount[SYSTEM:] success
    ...    f_mount[DATA:] success
    ...    fs_init done
    ...    open:SYSTEM:/res/base_res.bin 0
    ...    -------->font open
    ...    MAX1726X IC Version: 0x4031
    ...    LCD_OffOnBootup lcdId=9190
    ...    using CYTTSP5 ts driver
    ...    CYTTSP5: app mode
    ...    CYTTSP5 no need upgrade
    ...    ts_enable
    ...    lcd_display_on
    ...    gotoHomeScreen
    ...    is_resouce_match: base_res=16 7
    ...    is_resouce_match: res=3a 7, zk=16 7
    ...    on_resource_region_changed match:1
    ...    lannum:27
    ...    res file [SYSTEM:/res/dial/11.bin] unpacked
    ...    ui_set_language_value  lan = en
    ...    BindTipScreenView
    ...    lps27hhw_init success
    ...    ak_check_id id=c
        Run Keyword And Continue On Failure    Log Should Contain    ${log}    ${needle}
    END
    Run Keyword And Continue On Failure    Log Should Not Contain    ${log}    f_mkfs[

Stock Firmware Peripheral Survey
    [Documentation]    Informational (never fails). Logs every I2C/SPI transaction
    ...                of the sensor, power and haptic chips while the stock
    ...                firmware boots, plus extra listeners where the IMU might
    ...                sit (I2C1/I2C2/I2C3 0x6A/0x6B, SPI1/SPI2/SPI3 answering
    ...                LSM6DSO WHO_AM_I). tools/survey_report.py summarises the
    ...                result in the CI log.
    Boot Stock Firmware
    ${survey_log}=    Set Variable    ${STOCK_DIR}/gts2_survey.log
    Remove File    ${survey_log}
    Execute Command    machine LoadPlatformDescription @${CURDIR}/../emulator/platform/survey.repl
    Execute Command    sysbus.spi1.spi1_dev SetRegister 0x0F 0x6C
    Execute Command    sysbus.spi3.spi3_dev SetRegister 0x0F 0x6C
    Execute Command    logFile @${survey_log}
    Remove File    ${STOCK_DIR}/gts2_loghook.txt
    Execute Command    sysbus.cpu AddHook 0x0801121C "LOGHOOK_OUT = r'${STOCK_DIR}/gts2_loghook.txt'; execfile(r'${CURDIR}/../emulator/scripts/loghook.py')"
    FOR    ${bus}    IN    i2c1    i2c2    i2c3    i2c4    spi1    spi2    spi3
        Execute Command    logLevel 0 sysbus.${bus}
    END
    FOR    ${dev}    IN
    ...    sysbus.i2c1.lsm6dso    sysbus.i2c1.imu_i2c1_6b    sysbus.i2c2.imu_i2c2_6a    sysbus.i2c2.imu_i2c2_6b
    ...    sysbus.i2c3.imu_i2c3_6a    sysbus.i2c3.imu_i2c3_6b    sysbus.spi1.spi1_dev    sysbus.spi2.spi2_dev
    ...    sysbus.spi3.spi3_dev    sysbus.i2c2.lps27hhw    sysbus.i2c2.ak09918    sysbus.i2c2.tsl2584
    ...    sysbus.i2c2.i2c2_dev45    sysbus.i2c2.spl1601    sysbus.i2c4.max1726x    sysbus.i2c4.i2c4_dev28
    ...    sysbus.i2c4.aw86225    sysbus.i2c4.i2c4_dev20    sysbus.i2c4.i2c4_dev21
        Execute Command    logLevel 0 ${dev}
    END
    Execute Command    emulation RunFor "00:00:08"
    Tap    165    152
    Execute Command    emulation RunFor "00:00:01.5"
    Tap    165    152
    Execute Command    emulation RunFor "00:00:10"
    FOR    ${dev}    IN
    ...    sysbus.i2c1.lsm6dso    sysbus.i2c1.imu_i2c1_6b    sysbus.i2c2.imu_i2c2_6a    sysbus.i2c2.imu_i2c2_6b
    ...    sysbus.i2c3.imu_i2c3_6a    sysbus.i2c3.imu_i2c3_6b    sysbus.spi1.spi1_dev    sysbus.spi2.spi2_dev
    ...    sysbus.spi3.spi3_dev    sysbus.i2c2.tsl2584    sysbus.i2c2.i2c2_dev45    sysbus.i2c4.max1726x
    ...    sysbus.i2c4.i2c4_dev28    sysbus.i2c4.aw86225    sysbus.i2c4.i2c4_dev20    sysbus.i2c4.i2c4_dev21
        ${n}=    Execute Command    ${dev} TransactionCount
        Log To Console    SURVEY ${dev} transactions=${n.strip()}
    END
    Execute Command    sysbus.sram DumpBinary @${STOCK_DIR}/survey_sram.bin
