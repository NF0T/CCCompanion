# Everything except main() lives in a library, so tests link the same code.
add_library(cccompanion-lib STATIC
    database/Database.cpp
    database/Database.h
    database/Migrations.cpp
    database/SqlHelpers.h
    logbook/CardImages.cpp
    logbook/CardImages.h
    logbook/Contact.cpp
    logbook/Contact.h
    logbook/ContactStore.cpp
    logbook/ContactStore.h
    migrate/CcLoggerImport.cpp
    migrate/CcLoggerImport.h
    migrate/ParadoxTable.cpp
    migrate/ParadoxTable.h
    ui/MainWindow.cpp
    ui/MainWindow.h
)
target_include_directories(cccompanion-lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(cccompanion-lib PUBLIC Qt6::Sql Qt6::Widgets nf0t-core)

qt_add_executable(CCCompanion WIN32 app/main.cpp)
target_compile_definitions(CCCompanion PRIVATE APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(CCCompanion PRIVATE cccompanion-lib)

qt_add_executable(cccompanion-import app/import_main.cpp)
target_link_libraries(cccompanion-import PRIVATE cccompanion-lib)

install(TARGETS CCCompanion cccompanion-import BUNDLE DESTINATION . RUNTIME DESTINATION bin)
