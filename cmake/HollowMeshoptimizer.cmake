# Pinned, vendored upstream source. No configure-time download, binary or gltfpack executable.
function(hollow_add_meshoptimizer)
    set(MESHOPT_BUILD_DEMO OFF)
    set(MESHOPT_BUILD_GLTFPACK OFF)
    set(MESHOPT_BUILD_SHARED_LIBS OFF)
    set(MESHOPT_INSTALL OFF)
    add_subdirectory("${PROJECT_SOURCE_DIR}/ThirdParty/meshoptimizer"
        "${PROJECT_BINARY_DIR}/ThirdParty/meshoptimizer" EXCLUDE_FROM_ALL)
    set_target_properties(meshoptimizer PROPERTIES FOLDER "ThirdParty")
endfunction()
hollow_add_meshoptimizer()
