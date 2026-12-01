QT += core gui qml quick quickcontrols2 testlib dbus
CONFIG += c++20 testcase
TARGET = blue_tests
TEMPLATE = app

CONFIG += link_pkgconfig
PKGCONFIG += sqlite3

INCLUDEPATH += ../src

HEADERS += \
    ../src/backend.h \
    ../src/blueztransport.h \
    ../src/models.h \
    ../src/protocol.h \
    ../src/store.h \
    ../src/theme.h \
    ../src/translator.h \
    ../src/transport.h

SOURCES += \
    blue_tests.cpp \
    ../src/backend.cpp \
    ../src/blueztransport.cpp \
    ../src/models.cpp \
    ../src/protocol.cpp \
    ../src/store.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp
