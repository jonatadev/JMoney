cmake_minimum_required(VERSION 3.20)
project(JMoney VERSION 2.11.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(JMONEY_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

set(JMONEY_CORE_SOURCES
    src/domain/formatting.cpp
    src/domain/ledger.cpp
    src/domain/persistence.cpp
    src/domain/bacen_client.cpp
    src/tui/terminal.cpp
    src/tui/app.cpp
    src/tui/controllers/command_controller.cpp
    src/tui/controllers/modal_controller.cpp
    src/tui/controllers/view_controllers.cpp
    src/tui/views/splash_view.cpp
    src/tui/views/ledger_view.cpp
    src/tui/views/sisbacen_form_view.cpp
    src/tui/views/telemetry_view.cpp
    src/tui/views/modals.cpp
)

if(EMSCRIPTEN)
    add_compile_options(-Wall -Wextra -Wpedantic -O2)

    add_executable(jmoney
        src/web_main.cpp
        ${JMONEY_CORE_SOURCES}
    )

    target_include_directories(jmoney PRIVATE src)

    set_target_properties(jmoney PROPERTIES
        OUTPUT_NAME "jmoney"
        SUFFIX ".js"
    )

    target_link_options(jmoney PRIVATE
        -O2
        -sALLOW_MEMORY_GROWTH=1
        -sMODULARIZE=1
        -sEXPORT_NAME=createJMoneyModule
        -sENVIRONMENT=web
        -sNO_EXIT_RUNTIME=1
        -sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString,FS
        -sEXPORTED_FUNCTIONS=_jmoney_init,_jmoney_tick,_jmoney_key_event,_jmoney_is_running,_jmoney_restart,_jmoney_force_redraw,_jmoney_export_csv,_jmoney_set_bacen_rates,_jmoney_reset_demo,_jmoney_reload_from_vfs
    )
else()
    if(MINGW)
        add_compile_options(-Wall -Wextra -Wpedantic -O2)
        if(JMONEY_WARNINGS_AS_ERRORS)
            add_compile_options(-Werror)
        endif()
        add_link_options(-static -static-libgcc -static-libstdc++)
    elseif(MSVC)
        add_compile_options(/W4 /utf-8 /O2)
        if(JMONEY_WARNINGS_AS_ERRORS)
            add_compile_options(/WX)
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        add_compile_options(-Wall -Wextra -Wpedantic -O2)
        if(JMONEY_WARNINGS_AS_ERRORS)
            add_compile_options(-Werror)
        endif()
    endif()

    set(JMONEY_SOURCES
        src/main.cpp
        ${JMONEY_CORE_SOURCES}
    )

    if(WIN32)
        enable_language(RC)
        list(APPEND JMONEY_SOURCES assets/jmoney.rc)
    endif()

    add_executable(jmoney ${JMONEY_SOURCES})

    if(WIN32)
        target_link_libraries(jmoney PRIVATE winhttp)
    endif()

    target_include_directories(jmoney PRIVATE src)

    option(JMONEY_BUILD_TESTS "Build JMoney C++23 unit tests (doctest)" ON)
    if(JMONEY_BUILD_TESTS)
        enable_testing()

        add_executable(jmoney_tests
            tests/test_main.cpp
            tests/test_ledger_domain.cpp
            tests/test_tui_buffer.cpp
            ${JMONEY_CORE_SOURCES}
        )

        target_include_directories(jmoney_tests PRIVATE src)
        target_include_directories(jmoney_tests SYSTEM PRIVATE tests/third_party)

        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            # doctest v2.4.11 includes <ciso646>, which emits a libstdc++ 15 #warning under C++23 -Werror
            target_compile_options(jmoney_tests PRIVATE "-Wno-error=#warnings")
        endif()

        if(WIN32)
            target_link_libraries(jmoney_tests PRIVATE winhttp)
        endif()

        add_test(NAME jmoney_unit_tests COMMAND jmoney_tests)
        add_test(NAME jmoney_self_test COMMAND jmoney --self-test WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    endif()

    option(JMONEY_BUILD_BENCHMARKS "Build JMoney C++23 micro-benchmarks (nanobench)" OFF)
    if(JMONEY_BUILD_BENCHMARKS)
        add_executable(jmoney_benchmarks
            benchmarks/bench_jmoney.cpp
            ${JMONEY_CORE_SOURCES}
        )

        target_include_directories(jmoney_benchmarks PRIVATE src)
        target_include_directories(jmoney_benchmarks SYSTEM PRIVATE benchmarks/third_party)

        if(WIN32)
            target_link_libraries(jmoney_benchmarks PRIVATE winhttp)
        endif()
    endif()
endif()
