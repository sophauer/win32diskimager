/**********************************************************************
 *  This program is free software; you can redistribute it and/or     *
 *  modify it under the terms of the GNU General Public License       *
 *  as published by the Free Software Foundation; either version 2    *
 *  of the License, or (at your option) any later version.            *
 *                                                                    *
 *  This program is distributed in the hope that it will be useful,   *
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of    *
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the     *
 *  GNU General Public License for more details.                      *
 *                                                                    *
 *  You should have received a copy of the GNU General Public License *
 *  along with this program; if not, see http://gnu.org/licenses/     *
 *  ---                                                               *
 *  Copyright (C) 2009, Justin Davis <tuxdavis@gmail.com>             *
 *  Copyright (C) 2009-2017 ImageWriter developers                    *
 *                 https://sourceforge.net/projects/win32diskimager/  *
 **********************************************************************/

#ifndef WINVER
#define WINVER 0x0601
#endif

#include <QApplication>
#include <cstdlib>
#include <windows.h>
#include <winioctl.h>
#include "mainwindow.h"


int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationDisplayName(VER);
    app.setAttribute(Qt::AA_UseDesktopOpenGL);

    // The program's translations are built into the executable (translations.qrc),
    // so they work wherever the portable program is started from.
    QTranslator translator;
    if (translator.load(QLocale(), "diskimager", "_", ":/lang"))
        app.installTranslator(&translator);
    // Qt's own texts (standard buttons, file dialog), deployed next to the executable.
    QTranslator qtTranslator;
    if (qtTranslator.load(QLocale(), "qt", "_", QCoreApplication::applicationDirPath() + "/translations"))
        app.installTranslator(&qtTranslator);

    MainWindow* mainwindow = MainWindow::getInstance();
    mainwindow->show();
    return app.exec();
}
