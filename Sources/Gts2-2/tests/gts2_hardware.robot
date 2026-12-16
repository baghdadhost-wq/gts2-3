*** Settings ***
Documentation     Hardware tests for YOUR GTS 2 firmware, run on the Renode model.
...               Default image: the example firmware. Override with the
...               environment variables GTS2_FIRMWARE (path to .elf or .bin)
...               and GTS2_DEBUG_UART (default sysbus.uart4; USART2 is the Bluetooth HCI link).
...               The UART line protocol is defined in docs/TEST_CONTRACT.md.
Suite Setup       Setup
Suite Teardown    Teardown
Test Setup        Reset Emulation
Test Teardown     Test Teardown
Resource          ${RENODEKEYWORDS}
Resource          ${CURDIR}/gts2.resource

*** Variables ***
${FIRMWARE}       %{GTS2_FIRMWARE=${CURDIR}/../firmware/example/build/gts2_example.elf}
${DEBUG_UART}     %{GTS2_DEBUG_UART=sysbus.uart4}
${TIMEOUT}        10

*** Keywords ***
Boot Firmware
    Create GTS2 Machine
    Load Firmware Image    ${FIRMWARE}
    Set Battery    0x4C00    0xC520
    Create Terminal Tester    ${DEBUG_UART}    timeout=${TIMEOUT}

Haptic Register Should Be
    [Arguments]    ${reg}    ${expected}
    ${v}=    Execute Command    sysbus.i2c4.aw86225 GetRegister ${reg}
    Should Be Equal As Integers    ${v.strip()}    ${expected}    AW86225 register ${reg} is ${v.strip()}, stock value ${expected}

Set Battery
    [Documentation]    Test fixture for the MAX1726x model: RepSOC (1/256 %)
    ...                and VCell (78.125 uV/bit). Default 76 %, 3942 mV.
    [Arguments]    ${soc_raw}    ${vcell_raw}
    Execute Command    sysbus.i2c4.max1726x SetRegister16 0x06 ${soc_raw}
    Execute Command    sysbus.i2c4.max1726x SetRegister16 0x09 ${vcell_raw}

*** Test Cases ***
01 Vector Table Is Valid
    [Documentation]    Initial SP inside SRAM, reset handler inside flash/OCTOSPI with Thumb bit.
    Boot Firmware
    ${sp}=       Read Word    0x08000000
    ${reset}=    Read Word    0x08000004
    Should Be True    0x20000000 < ${sp} <= 0x200A0000    Initial SP ${sp} is outside SRAM
    ${entry}=    Evaluate    ${reset} & ~1
    Should Be True    (0x08000000 <= ${entry} < 0x08200000) or (0x90000000 <= ${entry} < 0x91000000)
    ...    Reset handler ${reset} is outside flash
    Should Be True    ${reset} & 1    Reset handler ${reset} lacks the Thumb bit

02 Firmware Boots And Prints Banner
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:BOOT

03 LSM6DSO Accelerometer And Gyro Responds
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:LSM6DSO:PASS
    Chip Should Have Been Accessed    sysbus.i2c1.lsm6dso

04 LPS27HHW Barometer Responds
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:LPS27HHW:PASS
    Chip Should Have Been Accessed    sysbus.i2c2.lps27hhw

05 AK09918 Magnetometer Responds
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:AK09918:PASS
    Chip Should Have Been Accessed    sysbus.i2c2.ak09918

06 System Clock Switches To PLL At 120 MHz
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:CLOCK:PASS
    ${cfgr}=    Read Word    0x40021008
    ${sws}=    Evaluate    (${cfgr} >> 2) & 0x3
    Should Be Equal As Integers    ${sws}    3    RCC_CFGR.SWS is not PLL (CFGR=${cfgr})

07 MCU Identifies As STM32L4R/L4S
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:MCU:PASS

08 Internal SRAM Read Write Test
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:SRAM:PASS

09 External PSRAM On FMC Read Write Test
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:PSRAM:PASS
    ${sig}=    Read Word    0x60000000
    Should Be Equal As Integers    ${sig}    0x47545332    PSRAM signature "GTS2" not found at 0x60000000

10 LPTIM1 Tick Timer Runs
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:LPTIM1:PASS

11 Hardware RNG Produces Data
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:RNG:PASS

12 MAX1726x Fuel Gauge Is Identified
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:MAX1726X:PASS id=0x4031
    Chip Should Have Been Accessed    sysbus.i2c4.max1726x

13 I2C4 Device 0x20 Responds
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:I2C4_0x20:PASS
    Chip Should Have Been Accessed    sysbus.i2c4.i2c4_dev20

14 MAX14745 PMIC Is Identified On I2C4
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:MAX14745:PASS id=0x0400
    Chip Should Have Been Accessed    sysbus.i2c4.i2c4_dev28

14b I2C4 Device 0x21 Responds
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:I2C4_0x21:PASS
    Chip Should Have Been Accessed    sysbus.i2c4.i2c4_dev21

14d CYTTSP5 Touch Controller Responds On I2C2
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:CYTTSP5:PASS
    Chip Should Have Been Accessed    sysbus.i2c2.cyttsp5

14c AW86225 Haptic Driver Is Identified On I2C4
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:AW86225:PASS
    Chip Should Have Been Accessed    sysbus.i2c4.aw86225

15 Wrong Chip ID Is Detected
    [Documentation]    Negative test: corrupt the LSM6DSO ID in the model and
    ...                require the firmware to report FAIL.
    Boot Firmware
    Execute Command    sysbus.i2c1.lsm6dso SetRegister 0x0F 0x00
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:LSM6DSO:FAIL

16 Missing Chip Is Detected Without Hanging
    [Documentation]    Negative test: the AK09918 is unplugged from the model
    ...                and the firmware must still finish its self-test.
    Boot Firmware
    Execute Command    sysbus.i2c2 Unregister sysbus.i2c2.ak09918
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:AK09918:FAIL
    Wait For Line On Uart    GTS2:SELFTEST:DONE

17 Self Test Reports Every Required Item
    Boot Firmware
    Start Emulation
    [Documentation]    Items must be reported in this order (see docs/TEST_CONTRACT.md).
    FOR    ${item}    IN    CLOCK    MCU    SRAM    PSRAM    LPTIM1    RNG
    ...    LSM6DSO    LPS27HHW    AK09918    CYTTSP5    MAX1726X    I2C4_0x20
    ...    I2C4_0x21    MAX14745    AW86225    HAPTIC    BATTERY    DISPLAY_ID    DMA2D
    ...    DISPLAY_FRAME    TOUCH    KEY
        Wait For Line On Uart    GTS2:SELFTEST:${item}:    timeout=${TIMEOUT}
    END

18 Self Test Completes Without Failures
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DONE pass=\\d+ fail=0    treatAsRegex=true

19 No Fault Is Reported
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DONE
    Run Keyword And Expect Error    *    Wait For Line On Uart    GTS2:FAULT    timeout=2

20 CPU Is Not Parked In A Fault Handler After One Second
    Boot Firmware
    Execute Command    emulation RunFor "00:00:01"
    CPU Should Not Be Parked In Fault Handlers

21 Display Panel ID Is Read Over DSI
    [Documentation]    DCS reads of DA/DB/DC must return the GTS 2 panel ID 00 91 90.
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DISPLAY_ID:PASS

22 DMA2D Fill Works
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DMA2D:PASS

23 Display Frame Is Transferred With The Test Pattern
    [Documentation]    TE on PF11 starts the refresh, the end-of-refresh interrupt
    ...                (IRQ 78) ends it, and the captured frame must show the
    ...                pattern from docs/TEST_CONTRACT.md.
    ${dir}=    Evaluate    tempfile.mkdtemp(prefix='gts2_frames_')    modules=tempfile
    Boot Firmware
    Execute Command    sysbus.dsi FrameDirectory @${dir}
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DISPLAY_FRAME:PASS
    ${refreshes}=    Execute Command    sysbus.dsi Refreshes
    Should Be True    int('${refreshes.strip()}', 0) >= 1    No DSI refresh happened
    Frame Pixel Should Be    ${dir}    5      5      0xF800
    Frame Pixel Should Be    ${dir}    20     20     0x0000
    Frame Pixel Should Be    ${dir}    60     150    0x07E0
    Frame Pixel Should Be    ${dir}    60     260    0x001F
    Frame Pixel Should Be    ${dir}    60     400    0xFFFF

24 Touch Controller Initialises
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:TOUCH:PASS vendor=0x04B4

25 Touch Events Are Reported In Screen Coordinates
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:DONE
    Execute Command    sysbus.i2c2.cyttsp5 Touch 100 200
    Wait For Line On Uart    GTS2:TOUCH:DOWN 100,200
    Execute Command    sysbus.i2c2.cyttsp5 Touch 120 210
    Wait For Line On Uart    GTS2:TOUCH:MOVE 120,210
    Execute Command    sysbus.i2c2.cyttsp5 Release
    Wait For Line On Uart    GTS2:TOUCH:UP

26 Key Press And Release Are Reported
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:KEY:PASS
    Wait For Line On Uart    GTS2:SELFTEST:DONE
    Execute Command    sysbus.gpioPortF OnGPIO 10 false
    Wait For Line On Uart    GTS2:KEY:0:DOWN
    Execute Command    sysbus.gpioPortF OnGPIO 10 true
    Wait For Line On Uart    GTS2:KEY:0:UP

27 Missing Touch Controller Is Detected Without Hanging
    Boot Firmware
    Execute Command    sysbus.i2c2 Unregister sysbus.i2c2.cyttsp5
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:TOUCH:FAIL
    Wait For Line On Uart    GTS2:SELFTEST:DONE

28 Battery Level And Voltage Are Read From The Fuel Gauge
    Boot Firmware
    Set Battery    0x3280    0xBB80
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:BATTERY:PASS soc=50 mv=3750

29 Implausible Battery Reading Is Reported
    [Documentation]    Negative test: an empty fuel gauge (0 V) must not pass.
    Boot Firmware
    Set Battery    0x0000    0x0000
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:BATTERY:FAIL
    Wait For Line On Uart    GTS2:SELFTEST:DONE

30 Wrong PMIC Chip ID Is Detected
    [Documentation]    Negative test: the stock firmware only accepts ChipId 0x04.
    Boot Firmware
    Execute Command    sysbus.i2c4.i2c4_dev28 SetRegister 0x00 0x05
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:MAX14745:FAIL id=0x0500

31 Haptic Configuration Matches The Stock Firmware
    [Documentation]    After haptic_config() every register the stock firmware
    ...                sets at boot holds the stock value (docs/DRIVERS.md).
    Boot Firmware
    Start Emulation
    Wait For Line On Uart    GTS2:SELFTEST:HAPTIC:PASS cfg=0x05B2FFFF
    Haptic Register Should Be    0x44    0x02
    Haptic Register Should Be    0x3A    0x10
    Haptic Register Should Be    0x77    0xC0
    Haptic Register Should Be    0x49    0x07
    Haptic Register Should Be    0x24    0x62
    Haptic Register Should Be    0x21    0x0E
    Haptic Register Should Be    0x1C    0x0C
    Haptic Register Should Be    0x43    0x80
    Haptic Register Should Be    0x09    0x02
