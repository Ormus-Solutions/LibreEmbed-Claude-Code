# Arm GNU Toolchain for Cortex-M4F. The same file works on macOS, Windows and Linux.
# The compiler comes from ARM_GCC_BIN (a -D option or an environment variable), or else from PATH.
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR cortex-m4)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES ARM_GCC_BIN)

if(NOT ARM_GCC_BIN AND DEFINED ENV{ARM_GCC_BIN})
    set(ARM_GCC_BIN "$ENV{ARM_GCC_BIN}")
endif()
if(ARM_GCC_BIN)
    file(TO_CMAKE_PATH "${ARM_GCC_BIN}" ARM_GCC_BIN)
    set(ARM_GCC_HINT PATHS "${ARM_GCC_BIN}" NO_DEFAULT_PATH)
endif()

# find_program adds .exe on Windows
find_program(ARM_GCC arm-none-eabi-gcc ${ARM_GCC_HINT} REQUIRED)
find_program(ARM_OBJCOPY arm-none-eabi-objcopy ${ARM_GCC_HINT} REQUIRED)
find_program(ARM_SIZE arm-none-eabi-size ${ARM_GCC_HINT} REQUIRED)
set(CMAKE_C_COMPILER "${ARM_GCC}")
set(CMAKE_ASM_COMPILER "${ARM_GCC}")
set(CMAKE_OBJCOPY "${ARM_OBJCOPY}" CACHE FILEPATH "" FORCE)
set(CMAKE_SIZE "${ARM_SIZE}" CACHE FILEPATH "" FORCE)

set(CPU "-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard")
set(CMAKE_C_FLAGS_INIT "${CPU} -ffunction-sections -fdata-sections -fno-common")
set(CMAKE_ASM_FLAGS_INIT "${CPU} -x assembler-with-cpp")
set(CMAKE_EXE_LINKER_FLAGS_INIT "${CPU}")
set(CMAKE_C_FLAGS_DEBUG_INIT "-Og -g3")
set(CMAKE_C_FLAGS_RELWITHDEBINFO "-O2 -g3" CACHE STRING "")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
