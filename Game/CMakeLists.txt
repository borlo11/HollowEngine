add_executable(HollowGame Main.cpp HollowGame.cpp HollowGame.h CubeGeometry.h SceneGeometry.h)
target_link_libraries(HollowGame PRIVATE Hollow::Engine)
add_dependencies(HollowGame HollowAssets)
if(MSVC)
    target_compile_options(HollowGame PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowGame PROPERTIES
    FOLDER Game
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:HollowGame>"
)
