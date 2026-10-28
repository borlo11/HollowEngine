add_executable(HollowGame Main.cpp HollowGame.cpp HollowGame.h CubeGeometry.h SceneGeometry.h AshValleyWorld.cpp AshValleyWorld.h)
target_link_libraries(HollowGame PRIVATE Hollow::Engine)

add_library(AshValleyGeometry STATIC NatureGeometry.cpp NatureGeometry.h RuralGeometry.cpp RuralGeometry.h
    ValleyLandscape.cpp ValleyLandscape.h TownGeometry.cpp TownGeometry.h TownPlan.cpp TownPlan.h
    VegetationPlan.cpp VegetationPlan.h ArchitectureGeometry.cpp ArchitectureGeometry.h
    VisualSettings.cpp VisualSettings.h StreetGeometry.cpp StreetGeometry.h
    NeighborhoodGeometry.cpp NeighborhoodGeometry.h StreetDetailGeometry.cpp StreetDetailGeometry.h
    TownDetailPlan.cpp TownDetailPlan.h ForestPilot.cpp ForestPilot.h NatureDetailPlan.cpp NatureDetailPlan.h)
target_link_libraries(AshValleyGeometry PUBLIC Hollow::Core)
if(MSVC)
    target_compile_options(AshValleyGeometry PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(AshValleyGeometry PROPERTIES FOLDER Game)

add_library(AshValleyRuntime STATIC AshValleyGame.cpp AshValleyGame.h AshValleyVersion.h PlayerController.cpp PlayerController.h
    ValleyScenery.cpp TownScenery.cpp TownDetailScenery.cpp NatureScenery.cpp CubeGeometry.h AshValleyWorld.cpp AshValleyWorld.h
    AuthoredModels.cpp AuthoredModels.h GeneralStoreScenery.cpp ForestPilotScenery.cpp ProfessionalNatureScenery.cpp)
target_link_libraries(AshValleyRuntime PUBLIC Hollow::Engine AshValleyGeometry)
if(MSVC)
    target_compile_options(AshValleyRuntime PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(AshValleyRuntime PROPERTIES FOLDER Game)
add_executable(AshValley Main.cpp)
target_link_libraries(AshValley PRIVATE AshValleyRuntime)
target_compile_definitions(AshValley PRIVATE HOLLOW_ASH_VALLEY_GAME=1)
add_dependencies(HollowGame HollowAssets)
add_dependencies(AshValley HollowAssets)
if(MSVC)
    target_compile_options(HollowGame PRIVATE /W4 /permissive- /utf-8)
    target_compile_options(AshValley PRIVATE /W4 /permissive- /utf-8)
endif()
set_target_properties(HollowGame PROPERTIES
    FOLDER Game
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:HollowGame>"
)
set_target_properties(AshValley PROPERTIES
    FOLDER Game
    VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:AshValley>"
)
