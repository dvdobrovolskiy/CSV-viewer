cmake_minimum_required(VERSION 3.20)
project(csv_viewer C)

add_executable(csv_viewer WIN32
    main.c
    app.rc
)
target_link_libraries(csv_viewer PRIVATE comdlg32 shell32 user32 gdi32)

if (MSVC)
    target_compile_options(csv_viewer PRIVATE /W4 /O2)
    target_compile_definitions(csv_viewer PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
else()
    target_compile_options(csv_viewer PRIVATE -O2 -Wall -Wextra)
    target_compile_definitions(csv_viewer PRIVATE UNICODE _UNICODE)
endif()
