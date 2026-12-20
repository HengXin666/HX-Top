cmake_minimum_required(VERSION 3.25)
project(hx-top VERSION 0.3.7 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

set(HX_APP_ID com.hengxin666.HXTop)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus Network Test)
qt_standard_project_setup(REQUIRES 6.8)
qt_policy(SET QTP0004 NEW)

add_subdirectory(src/core)

# HX-UI-Qt (QML module HxUi): chart tooltip, area chart and axis ticks come from here, pinned to a tag
include(FetchContent)
FetchContent_Declare(HxUiQt
    GIT_REPOSITORY https://github.com/HengXin666/HX-UI-Qt.git
    GIT_TAG v0.3.3
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(HxUiQt)

# hx-top: the CLI dispatch, then the QML GUI (module HXTop: C++ services in src/app, QML under qml/)
qt_add_executable(hx-top src/app/main.cpp)
set(HX_QML_SINGLETONS qml/Theme.qml qml/PageRegistry.qml qml/Dialogs.qml)
set_source_files_properties(${HX_QML_SINGLETONS} PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(hx-top
    URI HXTop
    VERSION 1.0
    # A page is one file in qml/pages plus one entry in qml/PageRegistry.qml
    QML_FILES
        ${HX_QML_SINGLETONS}
        qml/Main.qml
        qml/TitleBar.qml
        qml/Sidebar.qml
        qml/components/AppIcon.qml
        qml/components/AttentionRow.qml
        qml/components/BarRow.qml
        qml/components/Card.qml
        qml/components/Chart.qml
        qml/components/Chip.qml
        qml/components/Fact.qml
        qml/components/GroupRow.qml
        qml/components/HeatStrip.qml
        qml/components/HxButton.qml
        qml/components/HxCheck.qml
        qml/components/HxDialog.qml
        qml/components/LevelDot.qml
        qml/components/Mascot.qml
        qml/components/PageHeader.qml
        qml/components/PanelHead.qml
        qml/components/ProblemRow.qml
        qml/components/ProcessDetail.qml
        qml/components/ProcRow.qml
        qml/components/SectionHead.qml
        qml/components/Segmented.qml
        qml/components/StackBar.qml
        qml/components/StatTile.qml
        qml/components/Toast.qml
        qml/dialogs/AboutDialog.qml
        qml/dialogs/KillDialog.qml
        qml/dialogs/ProblemDialog.qml
        qml/dialogs/UpdateDialog.qml
        qml/pages/AppsPage.qml
        qml/pages/DevicePage.qml
        qml/pages/HistoryPage.qml
        qml/pages/history/SnapshotTable.qml
        qml/pages/OriginsPage.qml
        qml/pages/OverviewPage.qml
        qml/pages/overview/AttentionCard.qml
        qml/pages/overview/CpuCard.qml
        qml/pages/overview/DiskCard.qml
        qml/pages/overview/GpuCard.qml
        qml/pages/overview/MemoryCard.qml
        qml/pages/overview/NetCard.qml
        qml/pages/overview/PowerCard.qml
        qml/pages/overview/TopCard.qml
        qml/pages/PlaceholderPage.qml
        qml/pages/ProblemsPage.qml
        qml/pages/ProcessesPage.qml
        qml/pages/StoragePage.qml
        qml/pages/storage/CleanDialog.qml
        qml/pages/storage/CleanProgress.qml
        qml/pages/storage/CleanSection.qml
        qml/pages/storage/HealthSection.qml
        qml/pages/storage/SpaceMapSection.qml
        qml/pages/storage/Sunburst.qml
        qml/pages/NetworkPage.qml
        qml/pages/network/TopologyView.qml
        qml/pages/network/TopoNode.qml
        qml/pages/network/TopoWire.qml
    SOURCES
        src/app/AppInfo.cpp src/app/AppInfo.h
        src/app/DeviceViews.cpp
        src/app/Hx.cpp src/app/Hx.h
        src/app/HxFormat.cpp
        src/app/HistoryService.cpp src/app/HistoryService.h
        src/app/HxRows.cpp
        src/app/HxProblem.cpp
        src/app/HxOverview.cpp
        src/app/IconProvider.h
        src/app/PollingService.cpp src/app/PollingService.h
        src/app/RowModel.cpp src/app/RowModel.h
        src/app/SeriesPlot.cpp src/app/SeriesPlot.h
        src/app/StorageService.cpp src/app/StorageService.h
        src/app/Updater.cpp src/app/Updater.h
        src/app/StorageHealthService.cpp src/app/StorageHealthService.h
        src/app/DiskMapModel.cpp src/app/DiskMapModel.h
        src/app/NetChainService.cpp src/app/NetChainService.h
        src/app/NetTopologyService.cpp src/app/NetTopologyService.h
        src/app/TalkersService.cpp src/app/TalkersService.h
)
target_include_directories(hx-top PRIVATE src/app)
target_link_libraries(hx-top PRIVATE hxcore Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)
hxui_link(hx-top)
target_compile_options(hx-top PRIVATE -Wall -Wextra)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

include(GNUInstallDirs)
install(TARGETS hx-top RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

qt_add_resources(hx-top icons PREFIX /icons BASE data/icons/hicolor FILES
    data/icons/hicolor/256x256/com.hengxin666.HXTop.png data/icons/hicolor/64x64/com.hengxin666.HXTop.png)
qt_add_resources(hx-top mascot PREFIX /assets BASE data/mascot FILES
    data/mascot/head-calm.png data/mascot/head-busy.png data/mascot/head-happy.png
    data/mascot/head-alert.png data/mascot/head-concerned.png data/mascot/head-sleepy.png)
install(FILES data/${HX_APP_ID}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES data/${HX_APP_ID}.metainfo.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)
foreach(size 16 24 32 48 64 128 256 512)
    install(FILES data/icons/hicolor/${size}x${size}/${HX_APP_ID}.png
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps)
endforeach()
install(FILES data/icons/${HX_APP_ID}-symbolic.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/symbolic/apps)
