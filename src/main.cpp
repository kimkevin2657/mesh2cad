#include <QApplication>
#include <QSurfaceFormat>
#include <QVTKOpenGLNativeWidget.h>

#include "MainWindow.h"

int main(int argc, char *argv[])
{
    QSurfaceFormat fmt = QVTKOpenGLNativeWidget::defaultFormat();
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);

    MainWindow w;
    w.resize(1200, 800);
    w.show();

    return app.exec();
}
