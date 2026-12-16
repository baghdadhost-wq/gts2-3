*** Settings ***
Documentation     Shared keywords for the GTS 2 Renode test suites.
Resource          ${RENODEKEYWORDS}

*** Variables ***
${GTS2_SCRIPT}    ${CURDIR}/../emulator/scripts/gts2.resc

*** Keywords ***
Create GTS2 Machine
    [Documentation]    Builds the STM32L4R9 + GTS 2 board model (no firmware loaded).
    Execute Command    include @${GTS2_SCRIPT}

Load Firmware Image
    [Arguments]    ${path}
    ${is_elf}=    Evaluate    $path.lower().endswith('.elf')
    IF    ${is_elf}
        Execute Command    sysbus LoadELF @${path}
    ELSE
        Execute Command    sysbus LoadBinary @${path} 0x08000000
    END
    Execute Command    sysbus.cpu VectorTableOffset 0x08000000

Read Word
    [Arguments]    ${address}
    ${raw}=    Execute Command    sysbus ReadDoubleWord ${address}
    ${value}=    Convert To Integer    ${raw.strip()}
    RETURN    ${value}

Current PC
    ${raw}=    Execute Command    sysbus.cpu PC
    ${value}=    Convert To Integer    ${raw.strip()}
    RETURN    ${value}

CPU Should Not Be Parked In Fault Handlers
    [Documentation]    Heuristic: a fault handler that ends in an endless loop keeps
    ...                PC within a few bytes of its entry point.
    [Arguments]    ${vtor}=0x08000000
    ${pc}=    Current PC
    FOR    ${index}    ${name}    IN
    ...    2    NMI
    ...    3    HardFault
    ...    4    MemManage
    ...    5    BusFault
    ...    6    UsageFault
        ${vector}=    Evaluate    ${vtor} + 4 * ${index}
        ${handler}=    Read Word    ${vector}
        ${entry}=    Evaluate    ${handler} & ~1
        ${inside}=    Evaluate    ${entry} <= ${pc} < ${entry} + 0x40
        Should Not Be True    ${inside}    CPU is stuck in the ${name} handler (PC=${pc})
    END

Chip Should Have Been Accessed
    [Arguments]    ${chip}
    ${raw}=    Execute Command    ${chip} TransactionCount
    ${count}=    Convert To Integer    ${raw.strip()}
    Should Be True    ${count} > 0    Firmware never talked to ${chip} on the bus

Frame Pixel Should Be
    [Documentation]    Checks one RGB565 pixel of the first frame captured by
    ...                sysbus.dsi into ${directory} (see Gts2Dsi FrameDirectory).
    [Arguments]    ${directory}    ${x}    ${y}    ${expected}
    ${value}=    Evaluate    struct.unpack_from('<H', open(sorted(glob.glob(os.path.join($directory, 'frame_*.raw')))[0], 'rb').read(), 44 + (${y} * 348 + ${x}) * 2)[0]    modules=struct,glob,os
    Should Be Equal As Integers    ${value}    ${expected}    Pixel (${x},${y}) is ${value}, expected ${expected}
