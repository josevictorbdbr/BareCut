#include "core/Project.h"
#include "engine/Exporter.h"
#include "engine/MltEngine.h"
#include "ui/MainWindow.h"
#include "ui/theme/ThemeManager.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QMessageBox>
#include <QStyleFactory>

#include <cstdio>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("BareCut");
    QApplication::setOrganizationName("BareCut");
    QApplication::setApplicationVersion(BARECUT_VERSION);
    QApplication::setStyle(QStyleFactory::create("Fusion"));
    QApplication::setWindowIcon(QIcon(":/barecut.png"));

    // Installed copy: MLT loads its modules with their own folder as the DLL search path,
    // so the DLLs next to the exe must also be on PATH for the modules to find them.
    const QString appDir = QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    if (QFileInfo::exists(appDir + "/lib/mlt"))
        qputenv("PATH", (appDir + ";" + qEnvironmentVariable("PATH")).toLocal8Bit());

    QString error;
    if (!MltEngine::init(&error)) {
        QMessageBox::critical(nullptr, "BareCut", error);
        return 1;
    }

    // Headless render: barecut --export out.mp4|out.gif project.bcut
    const QStringList args = QApplication::arguments();
    if (args.size() >= 4 && args.at(1) == "--export") {
        Project project;
        if (!project.load(args.at(3), &error)) {
            fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
        Exporter exporter;
        ExportOptions opts;
        opts.path = args.at(2);
        if (opts.path.endsWith(".gif", Qt::CaseInsensitive)) {
            opts.gif = true;
            opts.width = 640;
            opts.height = (int(640.0 * project.settings().height / project.settings().width) + 1) & ~1;
        }
        int rc = 1;
        QObject::connect(&exporter, &Exporter::finished, &app, [&](bool ok, const QString &msg) {
            fprintf(stderr, "%s\n", qPrintable(msg));
            rc = ok ? 0 : 1;
            app.quit();
        });
        if (!exporter.start(project, opts, &error)) {
            fprintf(stderr, "%s\n", qPrintable(error));
            return 1;
        }
        app.exec();
        MltEngine::close();
        return rc;
    }

    ThemeManager::instance()->load();
    ThemeManager::instance()->apply();

    int rc = 0;
    {
        MainWindow w;
        w.show();
        if (args.size() > 1) w.openProject(args.at(1));
        rc = app.exec();
    }
    MltEngine::close();
    return rc;
}
