cmake_minimum_required(VERSION 3.21)
project(AetherPaint3D VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(AP_BUILD_APP "Build the Qt desktop application" ON)

# Static CRT to match the x64-windows-static vcpkg triplet.
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/W3 /utf-8 /permissive- /bigobj)
  add_compile_definitions(NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
  add_compile_options(-Wall -Wextra -Wno-missing-field-initializers)
endif()

find_package(assimp CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)\nfind_package(OpenEXR CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_path(STB_INCLUDE_DIR stb_image.h PATH_SUFFIXES stb REQUIRED)

add_library(apcore STATIC
  src/core/image.cpp
  src/core/mesh.cpp
  src/core/model_io.cpp
  src/core/layers.cpp
  src/core/brush.cpp
  src/core/materials.cpp
  src/core/render.cpp
  src/core/project.cpp)
target_include_directories(apcore PUBLIC src)
target_include_directories(apcore SYSTEM PRIVATE ${STB_INCLUDE_DIR})
target_link_libraries(apcore PUBLIC glm::glm assimp::assimp Threads::Threads OpenEXR::OpenEXR)

if(AP_BUILD_APP)
  find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)
  qt_add_executable(AetherPaint3D
    src/ui/main.cpp
    src/ui/mainwindow.cpp
    src/ui/viewport.cpp
    src/ui/uveditor.cpp
    src/ui/nodeeditor.cpp
    src/ui/renderstudio.cpp)
  if(WIN32)
    target_sources(AetherPaint3D PRIVATE resources/app.rc resources/app.manifest)
    target_compile_definitions(AetherPaint3D PRIVATE WIN32_LEAN_AND_MEAN)
  endif()
  target_link_libraries(AetherPaint3D PRIVATE apcore Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets)
  set_target_properties(AetherPaint3D PROPERTIES WIN32_EXECUTABLE ON)
  install(TARGETS AetherPaint3D RUNTIME DESTINATION .)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(ap_tests tests/tests.cpp)
  target_link_libraries(ap_tests PRIVATE apcore)
  add_test(NAME core COMMAND ap_tests)
endif()
