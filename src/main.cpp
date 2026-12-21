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
#include <QSettings>
#include <QStyleFactory>

#include <cstdio>
#include "engine/Player.h" // TEMP-PROBE
#include <QElapsedTimer>   // TEMP-PROBE
#include <QTimer>          // TEMP-PROBE

int main(int argc, char *argv[])
{
    QCoreApplication::setApplicationName("BareCut");
    QCoreApplication::setOrganizationName("BareCut");
    // Interface size from View > Interface size; Qt reads it when the app starts.
    const double uiScale = QSettings().value("ui/scale", 1.0).toDouble();
    if (uiScale > 0 && uiScale != 1.0) qputenv("QT_SCALE_FACTOR", QByteArray::number(uiScale));

    QApplication app(argc, argv);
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

    const QStringList args = QApplication::arguments();
    // Hardware encoder check, see Exporter::workingHardwareEncoders()
    if (args.size() == 3 && args.at(1) == "--test-encoder") {
        const bool ok = Exporter::testEncoder(args.at(2));
        MltEngine::close();
        return ok ? 0 : 1;
    }

    // TEMP-PROBE: barecut --probe-play project.bcut startFrame previewLongSide
    if (args.size() >= 5 && args.at(1) == "--probe-play") {
        Project project;
        if (!project.load(args.at(2), &error)) return 1;
        Player player;
        player.setPreviewSize(args.at(4).toInt());
        player.load(project);
        player.seek(args.at(3).toInt());
        int last = -1;
        QElapsedTimer t;
        QObject::connect(&player, &Player::positionChanged, &app, [&](int f) { last = f; });
        QTimer::singleShot(500, &app, [&] { player.play(); t.start(); });
        QTimer::singleShot(3500, &app, [&] {
            fprintf(stderr, "PROBE start=%d end=%d elapsed=%lldms rate=%.1ffps\n", args.at(3).toInt(), last,
                    t.elapsed(), (last - args.at(3).toInt()) * 1000.0 / t.elapsed());
            app.quit();
        });
        app.exec();
        return 0;
    }

    // Headless render: barecut --export out.mp4|out.gif project.bcut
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
        // Recovery first, then a project from the command line, else the start screen.
        bool ready = w.offerRecovery();
        if (!ready && args.size() > 1) ready = w.openProject(args.at(1));
        if (!ready) ready = w.showStartScreen();
        if (ready) {
            w.show();
            rc = app.exec();
        }
    }
    MltEngine::close();
    return rc;
}
