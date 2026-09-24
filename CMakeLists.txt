cmake_minimum_required(VERSION 3.16)
project(abc80 VERSION 1.2 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Multimedia)
qt_standard_project_setup()

qt_add_executable(abc80 WIN32
    # Emulated hardware (plain C)
    z80.c
    z80dis.c
    z80irq.c
    trace.c
    abc80_mem.c
    io.c
    disk.c
    rtc.c
    sound.c
    abc80font.c
    # Qt front end
    main.cpp
    abc80machine.cpp
    abc80screen.cpp
    abc80audio.cpp
    abc80files.cpp
    abc80window.cpp
)

# ROM images are compiled into the executable so it is self-contained.
qt_add_resources(abc80 "roms"
    PREFIX "/rom"
    FILES abcprom ufddos.hex abcdev.hex
)

# The error code card that sat under the real keyboard: a straightened
# photo (errlist.png, made from errlist.jpeg). errlist.xbm is the older,
# lower resolution scan of the Swedish edition.
qt_add_resources(abc80 "card"
    PREFIX "/card"
    FILES errlist.png
)

target_link_libraries(abc80 PRIVATE Qt6::Widgets Qt6::Multimedia)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(abc80 PRIVATE -Wall)
endif()

# Z80 core exerciser: ctest --test-dir build
enable_testing()
add_executable(z80test
    tests/z80test.c
    z80.c
    z80dis.c
    z80irq.c
    trace.c
    abc80_mem.c
)
target_include_directories(z80test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME z80core COMMAND z80test)

# Disk controller test: ctest --test-dir build
add_executable(disktest
    tests/disktest.c
    disk.c
    trace.c
)
target_include_directories(disktest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME diskcontroller COMMAND disktest)
