QT += core gui qml quick quickcontrols2 dbus svg network

CONFIG += c++20 release
QMAKE_CXXFLAGS_RELEASE += -O3 -flto=auto
QMAKE_LFLAGS_RELEASE += -flto=auto
TARGET = blue-messages
TEMPLATE = app

CONFIG += link_pkgconfig
PKGCONFIG += sqlite3

INCLUDEPATH += src
DEPENDPATH += src

HEADERS += \
    src/avatar.h \
    src/backend.h \
    src/blueztransport.h \
    src/iconprovider.h \
    src/ipc.h \
    src/mcp.h \
    src/models.h \
    src/portalfilepicker.h \
    src/platform.h \
    src/protocol.h \
    src/store.h \
    src/textfx.h \
    src/theme.h \
    src/translator.h \
    src/transport.h

SOURCES += \
    src/avatar.cpp \
    src/backend.cpp \
    src/blueztransport.cpp \
    src/iconprovider.cpp \
    src/ipc.cpp \
    src/main.cpp \
    src/mcp.cpp \
    src/models.cpp \
    src/portalfilepicker.cpp \
    src/platform.cpp \
    src/protocol.cpp \
    src/store.cpp \
    src/textfx.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
