cmake_minimum_required(VERSION 3.25)
project(mesh2cad LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt MOC
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

if (MSVC)
  add_compile_options(/W4 /permissive-)
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# --- Qt6
find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGLWidgets)

# --- JSON
find_package(nlohmann_json CONFIG REQUIRED)

# --- VTK
# Ensure we include FiltersModeling for vtkLoopSubdivisionFilter
find_package(VTK REQUIRED
  COMPONENTS
    CommonCore
    CommonDataModel
    CommonColor
    FiltersCore
    FiltersSources
    FiltersGeneral       # vtkFillHolesFilter
    FiltersGeometry
    FiltersModeling      # vtkLoopSubdivisionFilter (needed!)
    IOGeometry
    IOXML
    IOLegacy
    RenderingCore
    RenderingOpenGL2
    InteractionStyle
    GUISupportQt
)

add_executable(mesh2cad
  src/main.cpp
  src/MainWindow.h
  src/MainWindow.cpp
  src/Preprocess.h
  src/Preprocess.cpp
  src/UtilsVTK.h
  src/UtilsVTK.cpp
)

target_link_libraries(mesh2cad PRIVATE
  Qt6::Widgets
  Qt6::OpenGLWidgets
  nlohmann_json::nlohmann_json
  ${VTK_LIBRARIES}
)

vtk_module_autoinit(
  TARGETS mesh2cad
  MODULES ${VTK_LIBRARIES}
)

if (APPLE)
  set_target_properties(mesh2cad PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.synopex.mesh2cad"
  )
endif()
