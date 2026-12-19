QT += core gui widgets

CONFIG += c++17 windows
TEMPLATE = app
TARGET = DSHArchiveManager

SOURCES += src/main.cpp src/mainwindow.cpp src/dshstore.cpp
HEADERS += src/mainwindow.h src/dshstore.h
RC_FILE = app.rc

DESTDIR = build
OBJECTS_DIR = build/obj
MOC_DIR = build/moc
RCC_DIR = build/rcc
