/*
 * ABC80 emulator, Qt front end.
 */
#include <QApplication>
#include <QCommandLineParser>
#include <QMessageBox>

#include <cstdio>

#include "abc80audio.h"
#include "abc80machine.h"
#include "abc80screen.h"
#include "abc80window.h"
#include "patchlevel.h"

extern "C" {
#include "abc80files.h"
#include "trace.h"
}

static bool fail(const QString &message) {
  std::fprintf(stderr, "ABC80: %s\n", qPrintable(message));
  return false;
}

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  QApplication::setApplicationName("ABC80");
  QApplication::setApplicationVersion(VERSION);

  QCommandLineParser parser;
  parser.setApplicationDescription("Emulator for the Luxor ABC80");
  parser.addHelpOption();
  parser.addVersionOption();
  QCommandLineOption noBasic("b", "Don't load the BASIC interpreter PROM.");
  QCommandLineOption noDevice("d", "Don't load the UNX: device driver.");
  QCommandLineOption speed(QStringList() << "s" << "speed",
                           "CPU clock in MHz (default 3.0).", "mhz");
  QCommandLineOption trace(
      QStringList() << "t" << "trace",
      "Trace events: cpu, io, file, disk, all (comma separated).", "events");
  QCommandLineOption traceFile("tracefile", "Write trace output to a file.",
                               "file");
  QCommandLineOption dir(
      QStringList() << "D" << "dir",
      "Directory for the UNX: and LIB: devices (default: abcdir).",
      "directory");
  parser.addOption(noBasic);
  parser.addOption(noDevice);
  parser.addOption(speed);
  QCommandLineOption typeOpt("type",
                             "Type text into the emulator after start (\\n = "
                             "Return, \\p = pause 1 s).",
                             "text");
  parser.addOption(dir);
  parser.addOption(typeOpt);
  parser.addOption(trace);
  parser.addOption(traceFile);
  parser.addPositionalArgument("hexfile", "Intel-hex files to load.",
                               "[hexfile...]");
  parser.process(app);

  Abc80Window window;
  Abc80Screen &screen = *window.screen();

  Abc80Machine machine;
  Abc80Audio audio;
  QObject::connect(&screen, &Abc80Screen::keyPressed, &machine,
                   &Abc80Machine::keyPressed);
  QObject::connect(&screen, &Abc80Screen::keyReleased, &machine,
                   &Abc80Machine::keyReleased);
  QObject::connect(&window, &Abc80Window::resetRequested, &machine,
                   &Abc80Machine::reset);

  if (parser.isSet(dir)) {
    if (abcfiles_set_directory(parser.value(dir).toUtf8().constData()) != 0)
      return fail(QStringLiteral("no such directory: %1")
                      .arg(parser.value(dir))),
             1;
  } else {
    if (abcfiles_set_directory("abcdir") != 0)
      return fail(QStringLiteral("abcdir is missing")),1;
  }    

  if (parser.isSet(trace)) {
    int flags = 0;
    for (const QString &ev :
         parser.value(trace).split(',', Qt::SkipEmptyParts)) {
      if (ev == "cpu")
        flags |= TRACE_CPU;
      else if (ev == "io")
        flags |= TRACE_IO;
      else if (ev == "disk")
        flags |= TRACE_DISK;
      else if (ev == "cas")
        flags |= TRACE_CAS;
      else if (ev == "file")
        flags |= TRACE_PR;
      else if (ev == "all")
        flags |= TRACE_ALL;
      else
        return fail(QStringLiteral("unknown trace event: %1").arg(ev)), 1;
    }
    trace_init(flags, parser.value(traceFile).toUtf8().constData());
  }

  if (parser.isSet(speed)) {
    bool ok = false;
    double mhz = parser.value(speed).toDouble(&ok);
    if (!ok || mhz <= 0.0)
      return fail("invalid --speed value"), 1;
    machine.setClockMHz(mhz);
    audio.setClockMHz(mhz);
  }

  QString error;
  if (!parser.isSet(noBasic)) {
    if (!machine.loadBinary(":/rom/abcprom", &error))
      return fail(error), 1;
  }
  if (!parser.isSet(noDevice)) {
    /*
     * UFD-DOS (the floppy disk operating system, ufddos.hex, loaded
     * at 6000H) is currently disabled: its init installs the floppy
     * as default device in front of UNX:, and the disk emulation in
     * disk.c has no images to serve yet (it reads raw images named
     * mf0, hd0 etc. from the directory "abcdisk", which
     * disk_set_directory() changes). The ROM image is still
     * compiled in as a resource. To re-enable it, load it here before
     * the UNX: driver (the driver's startup hook at 604BH then
     * replaces the one in UFD-DOS), and make the driver's Init in
     * abcdev.asm jump to the UFD-DOS init again (see the comment
     * there):
     *
     *   if (!machine.loadHex(":/rom/ufddos.hex", &error))
     *       return fail(error), 1;
     */
    if (!machine.loadHex(":/rom/abcdev.hex", &error))
      return fail(error), 1;
  }
  for (const QString &file : parser.positionalArguments()) {
    if (!machine.loadHex(file, &error))
      return fail(error), 1;
  }

  window.show();
  machine.reset();
  machine.start();
  if (parser.isSet(typeOpt))
    machine.typeText(parser.value(typeOpt));

  return app.exec();
}
