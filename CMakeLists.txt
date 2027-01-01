cmake_minimum_required(VERSION 3.10)
project(xskeleton_compiler LANGUAGES C CXX)
set(TARGET_PROJECT "xskeleton_compiler")
set(COMPONENT_REGISTRY "")

include(FetchContent)
FetchContent_Declare(
  xcmake_tools
  GIT_REPOSITORY https://github.com/LIONant-depot/xcmake_tools.git
  GIT_TAG main
  GIT_SHALLOW TRUE
  SOURCE_DIR "${CMAKE_BINARY_DIR}/_deps/xcmake_tools"
)
FetchContent_MakeAvailable(xcmake_tools)
include(${CMAKE_BINARY_DIR}/_deps/xcmake_tools/Common.cmake)

add_executable(${TARGET_PROJECT}
  "source/compiler/main.cpp"
)

source_group("Skeleton_Compiler" FILES
  "source/compiler/main.cpp"
)

# Allow access to other plugins
target_include_directories(${TARGET_PROJECT} PRIVATE $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/../../>)

add_subdirectory("build/dependency" "${CMAKE_CURRENT_BINARY_DIR}/xskeleton_compiler")

# the compiler's translation unit passes MSVC's section limit in Debug (C1128), as xanim_package's does
if(MSVC)
  target_compile_options(${TARGET_PROJECT} PRIVATE /bigobj)
endif()


# copy the assimp dll into the project
if(WIN32) # assimp dll (Linux links assimp statically, see xraw3d)
  file(COPY ${CMAKE_SOURCE_DIR}/dependencies/assimp/BINARIES/Win32/bin/Release/assimp-vc143-mt.dll
       DESTINATION ${CMAKE_BINARY_DIR})

  file(COPY ${CMAKE_SOURCE_DIR}/dependencies/assimp/BINARIES/Win32/bin/Release/assimp-vc143-mt.dll
       DESTINATION ${CMAKE_BINARY_DIR}/Release)

  file(COPY ${CMAKE_SOURCE_DIR}/dependencies/assimp/BINARIES/Win32/bin/Release/assimp-vc143-mt.dll
       DESTINATION ${CMAKE_BINARY_DIR}/Debug)
endif()

ProcessComponents()