function(rgui_set_default_warnings target_name)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${target_name} PRIVATE
      -Wall
      -Wextra
      -Wpedantic
      -Wconversion
      -Wshadow
      -Wnon-virtual-dtor
    )
  endif()
endfunction()

function(rgui_enable_clang_tidy)
  find_program(CLANG_TIDY_BIN NAMES clang-tidy)
  if(CLANG_TIDY_BIN)
    message(STATUS "clang-tidy enabled: ${CLANG_TIDY_BIN}")
    set(CMAKE_CXX_CLANG_TIDY
      ${CLANG_TIDY_BIN};--config-file=${CMAKE_SOURCE_DIR}/.clang-tidy
      PARENT_SCOPE
    )
  else()
    message(STATUS "clang-tidy not found, skipping")
  endif()
endfunction()

function(rgui_add_format_targets)
  find_program(CLANG_FORMAT_BIN NAMES clang-format)
  if(NOT CLANG_FORMAT_BIN)
    message(STATUS "clang-format not found, skipping format targets")
    return()
  endif()

  file(GLOB_RECURSE RGUI_FORMAT_FILES
    ${CMAKE_SOURCE_DIR}/include/*.h
    ${CMAKE_SOURCE_DIR}/src/*.cc
  )

  add_custom_target(format
    COMMAND ${CLANG_FORMAT_BIN} -i ${RGUI_FORMAT_FILES}
    COMMENT "Formatting C++ sources with clang-format"
  )

  add_custom_target(format-check
    COMMAND ${CLANG_FORMAT_BIN} --dry-run --Werror ${RGUI_FORMAT_FILES}
    COMMENT "Checking C++ style with clang-format"
  )
endfunction()
