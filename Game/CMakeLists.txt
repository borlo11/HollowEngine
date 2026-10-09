add_executable(HollowGame Main.cpp HollowGame.cpp HollowGame.h CubeGeometry.h SceneGeometry.h)
target_compile_definitions(HollowGame PRIVATE HOLLOW_ENGINE_VERSION="0.07")
target_link_libraries(HollowGame PRIVATE Hollow::Engine)
if(MSVC)
    target_compile_options(HollowGame PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowGame PROPERTIES
    FOLDER Game
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:HollowGame>"
)
