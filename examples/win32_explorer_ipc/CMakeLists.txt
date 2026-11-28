cmake_minimum_required(VERSION 3.20)
project(SeerWin32ExplorerIpc LANGUAGES CXX)

add_executable(SeerWin32ExplorerIpc WIN32
    main.cpp
    async_pipe_client.h
    seer_ipc_service.h
    ui/explorer_window.cpp
    ui/explorer_window.h
    ui/file_browser.h
)

target_compile_features(SeerWin32ExplorerIpc PRIVATE cxx_std_17)
set_property(TARGET SeerWin32ExplorerIpc PROPERTY
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
)
if (MSVC)
    target_compile_options(SeerWin32ExplorerIpc PRIVATE /utf-8 /W4 /EHsc)
elseif (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(SeerWin32ExplorerIpc PRIVATE
        -Wall
        -Wextra
        -Wno-unknown-pragmas
    )
    if (MINGW)
        target_compile_options(SeerWin32ExplorerIpc PRIVATE -municode)
        target_link_options(SeerWin32ExplorerIpc PRIVATE -municode)
    endif()
endif()
target_include_directories(SeerWin32ExplorerIpc PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../.."
)
target_compile_definitions(SeerWin32ExplorerIpc PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)
target_link_libraries(SeerWin32ExplorerIpc PRIVATE
    user32
    gdi32
    comctl32
    advapi32
    shell32
    comdlg32
    ole32
)
