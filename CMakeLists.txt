cmake_minimum_required(VERSION 3.22)

project(peekpass VERSION 0.3.15 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Network)
if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS LinguistTools)
else()
    find_package(Qt6 OPTIONAL_COMPONENTS LinguistTools)
endif()

qt_standard_project_setup()

add_library(peekpass_core STATIC
    src/AppSettings.cpp
    src/AppSettings.h
    src/BwClient.cpp
    src/BwClient.h
    src/CliRunner.cpp
    src/CliRunner.h
    src/DesktopLifecycle.cpp
    src/DesktopLifecycle.h
    src/PasswordManager.cpp
    src/PasswordManager.h
    src/ProtonPassClient.cpp
    src/ProtonPassClient.h
    src/I18n.cpp
    src/I18n.h
    src/ItemDetailDialog.cpp
    src/ItemDetailDialog.h
    src/ItemDetailModel.cpp
    src/ItemDetailModel.h
    src/VaultSession.cpp
    src/VaultSession.h
    src/ItemAction.cpp
    src/ItemAction.h
    src/SecureClipboard.cpp
    src/SecureClipboard.h
    src/QuickWindow.cpp
    src/QuickWindow.h
    src/ReleaseUpdater.cpp
    src/ReleaseUpdater.h
    src/SettingsDialog.cpp
    src/SettingsDialog.h
    src/TotpGenerator.cpp
    src/TotpGenerator.h
    src/UpdateChecker.cpp
    src/UpdateChecker.h
    src/UpdateSignature.cpp
    src/UpdateSignature.h
    src/VaultProvider.h
    src/VaultTypes.h
    src/WinHotkey.cpp
    src/WinHotkey.h
    src/SingleInstance.cpp
    src/SingleInstance.h
)

target_include_directories(peekpass_core PUBLIC src)
target_link_libraries(peekpass_core PUBLIC Qt6::Widgets Qt6::Concurrent Qt6::Network)
target_compile_definitions(peekpass_core PUBLIC $<$<COMPILE_LANGUAGE:CXX>:PEEKPASS_VERSION="${PROJECT_VERSION}">)
qt_add_resources(peekpass_core "peekpass_icons"
    PREFIX "/"
    BASE "src"
    FILES
        src/icons/chevron-down-dark.png
        src/icons/chevron-down-light.png
        src/icons/chevron-up-dark.png
        src/icons/chevron-up-light.png
)
set(PEEKPASS_APP_SOURCES src/main.cpp)
if(WIN32)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/icons/peekpass.ico"
        "${CMAKE_CURRENT_BINARY_DIR}/peekpass.ico"
        COPYONLY
    )
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/peekpass.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/peekpass.rc"
        @ONLY
    )
    if(MINGW)
        add_custom_command(
            OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/peekpass_res.o"
            COMMAND "${CMAKE_RC_COMPILER}" -O coff -i "peekpass.rc" -o "peekpass_res.o"
            DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/peekpass.rc" "${CMAKE_CURRENT_BINARY_DIR}/peekpass.ico"
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            VERBATIM
        )
        list(APPEND PEEKPASS_APP_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/peekpass_res.o")
    else()
        list(APPEND PEEKPASS_APP_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/peekpass.rc")
    endif()
endif()
qt_add_executable(peekpass WIN32 ${PEEKPASS_APP_SOURCES})
target_link_libraries(peekpass PRIVATE peekpass_core)

set(PEEKPASS_TRANSLATIONS
    translations/peekpass_ko.ts
)

if(TARGET Qt6::lrelease)
    qt_add_lrelease(peekpass_core
        TS_FILES ${PEEKPASS_TRANSLATIONS}
        QM_FILES_OUTPUT_VARIABLE PEEKPASS_QM_FILES
    )

    qt_add_resources(peekpass_core "peekpass_i18n"
        PREFIX "/i18n"
        BASE "${CMAKE_CURRENT_BINARY_DIR}"
        FILES ${PEEKPASS_QM_FILES}
    )

    add_custom_target(peekpass_copy_translations ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:peekpass>/translations"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PEEKPASS_QM_FILES} "$<TARGET_FILE_DIR:peekpass>/translations"
        DEPENDS ${PEEKPASS_QM_FILES}
        VERBATIM
    )
    add_dependencies(peekpass_copy_translations peekpass_lrelease)
else()
    message(STATUS "Qt6::lrelease not found; skipping .qm translation compilation for local non-Windows build.")
endif()

if(WIN32)
    target_compile_definitions(peekpass_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(peekpass_core PUBLIC advapi32 bcrypt wtsapi32)
endif()

if(MSVC)
    target_compile_options(peekpass PRIVATE /utf-8)
    target_compile_options(peekpass_core PRIVATE /utf-8)
endif()

if(BUILD_TESTING)
    add_executable(peekpass_i18n_tests tests/I18nTests.cpp)
    target_link_libraries(peekpass_i18n_tests PRIVATE peekpass_core)
    set_target_properties(peekpass_i18n_tests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/i18n-tests"
    )
    if(TARGET Qt6::lrelease)
        target_compile_definitions(peekpass_i18n_tests PRIVATE PEEKPASS_HAS_TRANSLATIONS)
    endif()
    add_test(NAME i18n COMMAND peekpass_i18n_tests "${CMAKE_CURRENT_SOURCE_DIR}")
    set_tests_properties(i18n PROPERTIES TIMEOUT 30)

    add_executable(peekpass_fake_pass_cli
        tests/FakePassCli.cpp
    )
    target_link_libraries(peekpass_fake_pass_cli PRIVATE Qt6::Core)

    add_executable(peekpass_proton_tests
        tests/ProtonPassClientTests.cpp
    )
    target_link_libraries(peekpass_proton_tests PRIVATE peekpass_core)

    add_executable(peekpass_ui_tests tests/QuickWindowTests.cpp)
    target_link_libraries(peekpass_ui_tests PRIVATE peekpass_core)

    add_executable(peekpass_fake_bw_cli tests/FakeBwCli.cpp)
    target_link_libraries(peekpass_fake_bw_cli PRIVATE Qt6::Core)

    add_executable(peekpass_cli_runner_tests tests/CliRunnerTests.cpp)
    target_link_libraries(peekpass_cli_runner_tests PRIVATE peekpass_core)

    add_executable(peekpass_bw_tests tests/BwClientTests.cpp)
    target_link_libraries(peekpass_bw_tests PRIVATE peekpass_core)

    add_executable(peekpass_vault_item_detail_tests tests/VaultItemAndDetailTests.cpp)
    target_link_libraries(peekpass_vault_item_detail_tests PRIVATE peekpass_core)

    add_executable(peekpass_vault_provider_contract_tests
        tests/VaultProviderContractTests.cpp
        tests/FakeVaultProvider.h
    )
    target_include_directories(peekpass_vault_provider_contract_tests PRIVATE tests)
    target_link_libraries(peekpass_vault_provider_contract_tests PRIVATE peekpass_core)

    add_executable(peekpass_release_updater_tests tests/ReleaseUpdaterTests.cpp)
    target_link_libraries(peekpass_release_updater_tests PRIVATE peekpass_core)

    add_executable(peekpass_vault_session_tests tests/VaultSessionTests.cpp)
    target_link_libraries(peekpass_vault_session_tests PRIVATE peekpass_core)

    add_executable(peekpass_item_action_tests tests/ItemActionTests.cpp)
    target_link_libraries(peekpass_item_action_tests PRIVATE peekpass_core)

    add_executable(peekpass_desktop_lifecycle_tests tests/DesktopLifecycleTests.cpp)
    target_link_libraries(peekpass_desktop_lifecycle_tests PRIVATE peekpass_core)

    if(MSVC)
        target_compile_options(peekpass_i18n_tests PRIVATE /utf-8)
        target_compile_options(peekpass_fake_pass_cli PRIVATE /utf-8)
        target_compile_options(peekpass_fake_bw_cli PRIVATE /utf-8)
        target_compile_options(peekpass_proton_tests PRIVATE /utf-8)
        target_compile_options(peekpass_bw_tests PRIVATE /utf-8)
        target_compile_options(peekpass_cli_runner_tests PRIVATE /utf-8)
        target_compile_options(peekpass_ui_tests PRIVATE /utf-8)
        target_compile_options(peekpass_vault_item_detail_tests PRIVATE /utf-8)
        target_compile_options(peekpass_vault_provider_contract_tests PRIVATE /utf-8)
        target_compile_options(peekpass_release_updater_tests PRIVATE /utf-8)
        target_compile_options(peekpass_vault_session_tests PRIVATE /utf-8)
        target_compile_options(peekpass_item_action_tests PRIVATE /utf-8)
        target_compile_options(peekpass_desktop_lifecycle_tests PRIVATE /utf-8)
    endif()

    add_test(NAME cli_runner COMMAND peekpass_cli_runner_tests "$<TARGET_FILE:peekpass_fake_bw_cli>")
    add_test(NAME bw_client COMMAND peekpass_bw_tests "$<TARGET_FILE:peekpass_fake_bw_cli>")
    set_tests_properties(cli_runner bw_client PROPERTIES TIMEOUT 30)

    add_test(
        NAME proton_pass_client
        COMMAND peekpass_proton_tests "$<TARGET_FILE:peekpass_fake_pass_cli>"
    )
    set_tests_properties(proton_pass_client PROPERTIES TIMEOUT 30)
    add_test(NAME quick_window
        COMMAND peekpass_ui_tests "$<TARGET_FILE:peekpass_fake_pass_cli>" "$<TARGET_FILE:peekpass_fake_bw_cli>"
    )
    set_tests_properties(quick_window PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    add_test(NAME vault_item_detail COMMAND peekpass_vault_item_detail_tests)
    set_tests_properties(vault_item_detail PROPERTIES TIMEOUT 30)
    add_test(NAME vault_provider_contract
        COMMAND peekpass_vault_provider_contract_tests
            "$<TARGET_FILE:peekpass_fake_bw_cli>"
            "$<TARGET_FILE:peekpass_fake_pass_cli>"
    )
    set_tests_properties(vault_provider_contract PROPERTIES TIMEOUT 30)
    add_test(NAME release_updater COMMAND peekpass_release_updater_tests)
    set_tests_properties(release_updater PROPERTIES TIMEOUT 30)

    add_test(NAME vault_session COMMAND peekpass_vault_session_tests)
    add_test(NAME item_action COMMAND peekpass_item_action_tests)
    set_tests_properties(vault_session item_action PROPERTIES TIMEOUT 30)
    set_tests_properties(item_action PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_test(NAME desktop_lifecycle COMMAND peekpass_desktop_lifecycle_tests)
    set_tests_properties(desktop_lifecycle PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if(NOT WIN32)
        # Fake CLIs print Qt locale warnings under LANG=C, which breaks stderr assertions.
        set_property(TEST i18n proton_pass_client quick_window cli_runner bw_client vault_item_detail vault_provider_contract release_updater vault_session item_action desktop_lifecycle APPEND PROPERTY
            ENVIRONMENT "LC_ALL=C.UTF-8")
    endif()

    if(WIN32)
        cmake_path(GET CMAKE_CXX_COMPILER PARENT_PATH PEEKPASS_COMPILER_DIR)
        cmake_path(NATIVE_PATH PEEKPASS_COMPILER_DIR NORMALIZE PEEKPASS_COMPILER_NATIVE_DIR)
        set_property(TEST i18n proton_pass_client quick_window cli_runner bw_client vault_item_detail vault_provider_contract release_updater vault_session item_action desktop_lifecycle APPEND PROPERTY
            ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<SHELL_PATH:$<TARGET_FILE_DIR:Qt6::Core>>"
                "PATH=path_list_prepend:${PEEKPASS_COMPILER_NATIVE_DIR}"
        )
    endif()
endif()

install(TARGETS peekpass
    BUNDLE DESTINATION .
    RUNTIME DESTINATION bin
)
