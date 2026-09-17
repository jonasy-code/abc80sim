/*
 * ABC80 emulator, Qt front end.
 */
#include <QApplication>
#include <QCommandLineParser>
#include <QMessageBox>

#include <cstdio>

#include "abc80machine.h"
#include "abc80screen.h"
#include "patchlevel.h"

static bool fail(const QString &message)
{
    std::fprintf(stderr, "ABC80: %s\n", qPrintable(message));
    return false;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QApplication::setApplicationName("ABC80");
    QApplication::setApplicationVersion(VERSION);

    QCommandLineParser parser;
    parser.setApplicationDescription("Emulator for the Luxor ABC80");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption noBasic("b", "Don't load the BASIC interpreter PROM.");
    QCommandLineOption noDevice("d", "Don't load the UNX: device driver.");
    parser.addOption(noBasic);
    parser.addOption(noDevice);
    parser.addPositionalArgument("hexfile", "Intel-hex files to load.", "[hexfile...]");
    parser.process(app);

    Abc80Screen screen;
    screen.setWindowTitle("ABC80");

    Abc80Machine machine;
    QObject::connect(&screen, &Abc80Screen::keyPressed,
                     &machine, &Abc80Machine::keyPressed);
    QObject::connect(&screen, &Abc80Screen::keyReleased,
                     &machine, &Abc80Machine::keyReleased);

    QString error;
    if (!parser.isSet(noBasic)) {
        if (!machine.loadBinary(":/rom/abcprom", &error))
            return fail(error), 1;
    }
    if (!parser.isSet(noDevice)) {
        if (!machine.loadHex(":/rom/ufddos.hex", &error))
            return fail(error), 1;
        if (!machine.loadHex(":/rom/abcdev.hex", &error))
            return fail(error), 1;
    }
    for (const QString &file : parser.positionalArguments()) {
        if (!machine.loadHex(file, &error))
            return fail(error), 1;
    }

    screen.show();
    machine.reset();
    machine.start();

    return app.exec();
}
