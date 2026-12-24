# SPDX-FileCopyrightText: (C) 2025 Deskflow Developers
# SPDX-License-Identifier: MIT

add_subdirectory(config)
add_subdirectory(core)

create_test(
  NAME LoggerTests
  DEPENDS gui
  SOURCE LoggerTests.cpp
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/src/lib/gui"
)

if(WIN32)
  create_test(
    NAME LoginShortcutTests
    DEPENDS gui
    SOURCE LoginShortcutTests.cpp
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
  )
  # Settings opens the Windows profile before setSettingsFile() takes effect. Bootstrap it in portable mode.
  set_target_properties(LoginShortcutTests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/login-shortcut")
  add_custom_command(TARGET LoginShortcutTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:LoginShortcutTests>/settings"
    COMMAND ${CMAKE_COMMAND} -E touch "$<TARGET_FILE_DIR:LoginShortcutTests>/settings/Deskflow.conf"
    VERBATIM
  )
endif()
