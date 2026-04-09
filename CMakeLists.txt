cmake_minimum_required(VERSION 3.25)

project(richard_gui LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(RGUI_ENABLE_CLANG_TIDY "Enable clang-tidy if available" ON)
option(RGUI_ENABLE_FORMAT_TARGET "Enable clang-format targets if available" ON)

include(cmake/CompilerOptions.cmake)
include(CTest)

add_library(rgui_common
  src/common/base/status.cc
  src/common/base/geometry.cc
  src/common/base/runtime_paths.cc
  src/common/gfx/ascii_bitmap_font.cc
)
target_include_directories(rgui_common PUBLIC ${CMAKE_SOURCE_DIR}/include)
rgui_set_default_warnings(rgui_common)

add_library(rgui_platform_linux
  src/platform/linux/socket/unix_socket_channel.cc
  src/platform/linux/shm/shared_memory.cc
  src/platform/linux/vt/vt_guard.cc
)
target_include_directories(rgui_platform_linux PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_platform_linux PUBLIC rgui_common)
rgui_set_default_warnings(rgui_platform_linux)

add_library(rgui_backend_display_fbdev
  src/backend/display/fbdev/display_backend_fbdev.cc
)
target_include_directories(rgui_backend_display_fbdev PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_backend_display_fbdev PUBLIC rgui_common)
rgui_set_default_warnings(rgui_backend_display_fbdev)

add_library(rgui_backend_input_evdev
  src/backend/input/evdev/input_backend_evdev.cc
)
target_include_directories(rgui_backend_input_evdev PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_backend_input_evdev PUBLIC rgui_common)
rgui_set_default_warnings(rgui_backend_input_evdev)

add_library(rgui_theme
  src/server/theme/theme_path.cc
  src/server/theme/theme_layout.cc
  src/server/theme/theme_defaults.cc
  src/server/theme/theme_model.cc
)
target_include_directories(rgui_theme PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_theme PUBLIC rgui_common)
rgui_set_default_warnings(rgui_theme)

add_library(rgui_server
  src/server/bootstrap/server_runtime.cc
  src/server/bootstrap/runtime_interaction_service.cc
  src/server/bootstrap/runtime_pointer_target_resolver.cc
  src/server/bootstrap/runtime_client_messenger.cc
  src/server/bootstrap/runtime_window_action_service.cc
  src/server/bootstrap/runtime_policies.cc
  src/server/bootstrap/runtime_client_ops.cc
  src/server/bootstrap/client_message_dispatch.cc
  src/server/bootstrap/client_message_handlers_control.cc
  src/server/bootstrap/client_message_handlers_window.cc
  src/server/bootstrap/client_message_handlers_surface.cc
  src/server/bootstrap/ipc_runtime_utils.cc
  src/server/bootstrap/client_connection.cc
  src/server/bootstrap/client_liveness.cc
  src/server/wm/window_manager.cc
  src/server/window_chrome/window_chrome_geometry.cc
  src/server/compositor/compositor.cc
  src/server/resources/session.cc
  src/server/taskbar/taskbar.cc
)
target_include_directories(rgui_server PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_server
  PUBLIC
    rgui_common
    rgui_platform_linux
    rgui_backend_display_fbdev
    rgui_backend_input_evdev
    rgui_theme
)
rgui_set_default_warnings(rgui_server)

add_library(rgui_client
  src/client/runtime/runtime.cc
)
target_include_directories(rgui_client PUBLIC ${CMAKE_SOURCE_DIR}/include)
target_link_libraries(rgui_client PUBLIC rgui_common rgui_platform_linux)
rgui_set_default_warnings(rgui_client)

add_executable(rgui_demo_desktop
  src/apps/demo_desktop/main.cc
  src/apps/common/session_plan.cc
  src/apps/common/session_programs.cc
  src/apps/common/session_processes.cc
  src/apps/common/session_supervisor.cc
)
target_link_libraries(rgui_demo_desktop PRIVATE rgui_server)
rgui_set_default_warnings(rgui_demo_desktop)

add_executable(rgui_demo_paint src/apps/demo_paint/main.cc)
target_link_libraries(rgui_demo_paint PRIVATE rgui_client)
rgui_set_default_warnings(rgui_demo_paint)

add_executable(rgui_demo_terminal src/apps/demo_terminal/main.cc)
target_link_libraries(rgui_demo_terminal PRIVATE rgui_client)
rgui_set_default_warnings(rgui_demo_terminal)

add_executable(rgui_demo_welcome src/apps/demo_welcome/main.cc)
target_link_libraries(rgui_demo_welcome PRIVATE rgui_client)
rgui_set_default_warnings(rgui_demo_welcome)

add_executable(rgui_demo_taskbar src/apps/demo_taskbar/main.cc)
target_link_libraries(rgui_demo_taskbar PRIVATE rgui_client rgui_theme)
rgui_set_default_warnings(rgui_demo_taskbar)

add_executable(rgui_demo_background src/apps/demo_background/main.cc)
target_link_libraries(rgui_demo_background PRIVATE rgui_client rgui_theme)
rgui_set_default_warnings(rgui_demo_background)

if(RGUI_ENABLE_CLANG_TIDY)
  rgui_enable_clang_tidy()
endif()

if(RGUI_ENABLE_FORMAT_TARGET)
  rgui_add_format_targets()
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
