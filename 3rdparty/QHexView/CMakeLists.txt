cmake_minimum_required(VERSION 3.12)

project(QHexView LANGUAGES CXX)

find_package(
    Qt6
    COMPONENTS Widgets Gui Concurrent
    REQUIRED)

set(CMAKE_INCLUDE_CURRENT_DIR TRUE)

add_library(
    QHexView STATIC
    document/buffer/qhexreadsession.cpp
    document/buffer/qhexreadsession.h
    document/buffer/qfilebuffer.cpp
    document/buffer/qfilebuffer.h
    document/commands/hex/hexcommand.cpp
    document/commands/hex/hexcommand.h
    document/commands/hex/insertcommand.cpp
    document/commands/hex/insertcommand.h
    document/commands/hex/appendcommand.h
    document/commands/hex/appendcommand.cpp
    document/commands/hex/removecommand.cpp
    document/commands/hex/removecommand.h
    document/commands/hex/replacecommand.cpp
    document/commands/hex/replacecommand.h
    document/commands/meta/metaremovecommand.cpp
    document/commands/meta/metaremovecommand.h
    document/commands/meta/metaremoveposcommand.cpp
    document/commands/meta/metaremoveposcommand.h
    document/commands/meta/metareplacecommand.cpp
    document/commands/meta/metareplacecommand.h
    document/commands/meta/metaclearcommand.cpp
    document/commands/meta/metaclearcommand.h
    document/commands/meta/metaaddcommand.h
    document/commands/meta/metaaddcommand.cpp
    document/commands/meta/metacommand.cpp
    document/commands/meta/metacommand.h
    document/commands/bookmark/bookmarkaddcommand.cpp
    document/commands/bookmark/bookmarkaddcommand.h
    document/commands/bookmark/bookmarkclearcommand.cpp
    document/commands/bookmark/bookmarkclearcommand.h
    document/commands/bookmark/bookmarkcommand.cpp
    document/commands/bookmark/bookmarkcommand.h
    document/commands/bookmark/bookmarkremovecommand.cpp
    document/commands/bookmark/bookmarkremovecommand.h
    document/commands/bookmark/bookmarkreplacecommand.cpp
    document/commands/bookmark/bookmarkreplacecommand.h
    document/commands/baseaddrcommand.cpp
    document/commands/baseaddrcommand.h
    document/commands/undocommandbase.h
    document/commands/undocommandbase.cpp
    document/qhexcursor.cpp
    document/qhexcursor.h
    document/qhexdocument.cpp
    document/qhexdocument.h
    document/qhexmetadata.cpp
    document/qhexmetadata.h
    document/glyphrenderer.cpp
    document/glyphrenderer.h
    document/qhexrenderer.cpp
    document/qhexrenderer.h
    document/qhexregionobject.h
    document/qhexundostack.h
    document/qhexundostack.cpp
    document/buffer/qhexstorage.cpp
    document/buffer/qhexstorage.h
    qhexview.h
    qhexview.cpp)

set_target_properties(
    QHexView
    PROPERTIES AUTOMOC ON
               CXX_STANDARD 17
               CXX_STANDARD_REQUIRED ON)

target_compile_definitions(
    QHexView PUBLIC QHEXVIEW_FIND_LIMIT=1000 QHEXVIEW_BOOKMARK_LIMIT=100
                    QHEXVIEW_METADATA_LIMIT=800 QHEXVIEW_COMMENT_LIMIT=100)

target_link_libraries(
    QHexView PRIVATE Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Gui
                     Qt${QT_VERSION_MAJOR}::Concurrent)
