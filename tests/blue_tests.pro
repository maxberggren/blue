QT += core gui qml quick quickcontrols2 testlib dbus network
CONFIG += c++20 testcase
TARGET = blue_tests
TEMPLATE = app

CONFIG += link_pkgconfig
PKGCONFIG += sqlite3

INCLUDEPATH += ../src

HEADERS += \
    ../src/avatar.h \
    ../src/backend.h \
    ../src/blueztransport.h \
    ../src/ipc.h \
    ../src/mcp.h \
    ../src/models.h \
    ../src/portalfilepicker.h \
    ../src/platform.h \
    ../src/protocol.h \
    ../src/store.h \
    ../src/textfx.h \
    ../src/theme.h \
    ../src/translator.h \
    ../src/transport.h

SOURCES += \
    blue_tests.cpp \
    ../src/avatar.cpp \
    ../src/backend.cpp \
    ../src/blueztransport.cpp \
    ../src/ipc.cpp \
    ../src/mcp.cpp \
    ../src/models.cpp \
    ../src/portalfilepicker.cpp \
    ../src/platform.cpp \
    ../src/protocol.cpp \
    ../src/store.cpp \
    ../src/textfx.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp
