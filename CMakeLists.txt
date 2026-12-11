# Bilbo le Hobbit (original Xbox), statically recompiled

cmake_minimum_required(VERSION 3.25)
project(game LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# the SDK: sdk/ here, two folders up inside the SDK's templates, a checkout beside this repository, else downloaded
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sdk/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/sdk)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../..)
elseif(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp/cmake/XbeRecomp.cmake)
    set(SDK ${CMAKE_CURRENT_SOURCE_DIR}/../XboxXBE-Recomp)
else()
    include(FetchContent)
    FetchContent_Declare(xbe_sdk GIT_REPOSITORY https://github.com/TGP482/XboxXBE-Recomp.git GIT_TAG main)
    FetchContent_MakeAvailable(xbe_sdk)
    set(SDK ${xbe_sdk_SOURCE_DIR})
endif()
include(${SDK}/cmake/XbeRecomp.cmake)

file(GLOB XBE_HOST_SOURCES CONFIGURE_DEPENDS src/*/*.cpp)
list(FILTER XBE_HOST_SOURCES EXCLUDE REGEX "/src/game/")

# the config of the release in assets, told by its default.xbe's SHA-1. The executable runs both releases
# (src/common/game_info.cpp); the one found here is the one build.bat recompiles, the other is built at its first start.
set(GAME_CONFIG game.toml)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xbe)
    file(SHA1 ${CMAKE_CURRENT_SOURCE_DIR}/assets/default.xbe GAME_SHA1)
    if(GAME_SHA1 STREQUAL "5490a7421ffc362b429ae8f5afcf2da9a02c6600")
        message(STATUS "Game release: Europe (config/game.toml)")
    elseif(GAME_SHA1 STREQUAL "3a71a6dd824975eef1e769b71905a9ac441aa041")
        set(GAME_CONFIG game_us.toml)
        message(STATUS "Game release: USA / Asia (config/game_us.toml)")
    else()
        message(FATAL_ERROR "assets/default.xbe is not a supported release, SHA-1 ${GAME_SHA1}")
    endif()
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS config/${GAME_CONFIG})
file(STRINGS config/${GAME_CONFIG} GAME_PARTITIONS REGEX "^partitions *=")
string(REGEX MATCH "[0-9]+" GAME_PARTITIONS "${GAME_PARTITIONS}")

# target name = GAME_EXE in build.bat, xbe = GAME_XBE
add_xbe_image(BilboRecomp default.xbe ${GAME_CONFIG} ${GAME_PARTITIONS} game)
