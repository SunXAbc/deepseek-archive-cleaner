QT += core
CONFIG += c++17 console
CONFIG -= app_bundle
TEMPLATE = app
TARGET = cliaudit

SOURCES += ../src/cliaudit.cpp ../src/dshstore.cpp
HEADERS += ../src/dshstore.h

DESTDIR = ../build
OBJECTS_DIR = obj
MOC_DIR = moc
