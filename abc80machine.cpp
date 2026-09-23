#include "abc80machine.h"

#include <QFile>

#include <cstdio>

extern "C" {
#include "abcio.h"
#include "screen.h"
#include "z80.h"
}

/*
 * The Z80 core calls this before every instruction; returning true
 * makes z80_run() return. We stop when the current frame's T-state
 * budget is used up.
 */
static uint64_t s_frameEnd;

extern "C" bool z80_poll_external(void) { return TSTATE >= s_frameEnd; }

Abc80Machine::Abc80Machine(QObject *parent)
    : QObject(parent), m_mhz(DefaultClockMHz), m_halted(false),
      m_typingKeyDown(false) {
  mem_init();
  io_init();

  m_timer.setTimerType(Qt::PreciseTimer);
  m_timer.setInterval(FrameMilliseconds);
  connect(&m_timer, &QTimer::timeout, this, &Abc80Machine::tick);
}

bool Abc80Machine::loadBinary(const QString &path, QString *error) {
  if (!applyBinary(path, error))
    return false;
  m_images += QStringLiteral("B:") + path;
  return true;
}

bool Abc80Machine::applyBinary(const QString &path, QString *error) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) {
    if (error)
      *error = QStringLiteral("Can't open %1").arg(path);
    return false;
  }
  QByteArray data = f.read(0x4000);
  memcpy(mem_rom_address(), data.constData(), data.size());
  return true;
}

static int hexDigit(char c) {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  return -1;
}

static int hexByte(const QByteArray &line, int pos) {
  if (pos + 1 >= line.size())
    return -1;
  int hi = hexDigit(line[pos]);
  int lo = hexDigit(line[pos + 1]);
  if (hi < 0 || lo < 0)
    return -1;
  return (hi << 4) | lo;
}

/*
 * Load an Intel-hex file. Only data (type 0) and end-of-file (type 1)
 * records are handled; the checksum is not verified.
 */
bool Abc80Machine::loadHex(const QString &path, QString *error) {
  if (!applyHex(path, error))
    return false;
  m_images += QStringLiteral("H:") + path;
  return true;
}

bool Abc80Machine::applyHex(const QString &path, QString *error) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    if (error)
      *error = QStringLiteral("Can't open %1").arg(path);
    return false;
  }

  uchar *memory = mem_rom_address();
  int lineno = 0;
  while (!f.atEnd()) {
    QByteArray line = f.readLine().trimmed();
    lineno++;
    if (line.isEmpty())
      continue;
    if (line[0] != ':') {
      if (error)
        *error = QStringLiteral("%1:%2: invalid Intel-hex record")
                     .arg(path)
                     .arg(lineno);
      return false;
    }
    int len = hexByte(line, 1);
    int ahi = hexByte(line, 3);
    int alo = hexByte(line, 5);
    int type = hexByte(line, 7);
    if (len < 0 || ahi < 0 || alo < 0 || type < 0) {
      if (error)
        *error = QStringLiteral("%1:%2: malformed Intel-hex record")
                     .arg(path)
                     .arg(lineno);
      return false;
    }
    if (type == 1)
      break;
    if (type != 0)
      continue;

    int address = (ahi << 8) | alo;
    for (int i = 0; i < len; i++) {
      int b = hexByte(line, 9 + 2 * i);
      if (b < 0) {
        if (error)
          *error = QStringLiteral("%1:%2: short Intel-hex record")
                       .arg(path)
                       .arg(lineno);
        return false;
      }
      memory[(address + i) & 0xffff] = static_cast<uchar>(b);
    }
  }
  return true;
}

void Abc80Machine::setClockMHz(double mhz) {
  if (mhz > 0.0)
    m_mhz = mhz;
}

void Abc80Machine::reset() {
  QString error;
  for (const QString &image : m_images) {
    QString path = image.mid(2);
    bool ok = image.startsWith(QLatin1Char('B')) ? applyBinary(path, &error)
                                                 : applyHex(path, &error);
    if (!ok)
      fprintf(stderr, "ABC80: reset: %s\n", qPrintable(error));
  }
  m_typing.clear();
  m_typingKeyDown = false;
  io_reset();
  z80_reset();
  m_halted = false;
  s_frameEnd = TSTATE;
}

void Abc80Machine::start() {
  m_clock.start();
  m_framesRun = 0;
  m_timer.start();
}

/*
 * Timer tick: run as many frames as real time says are due. Timers are
 * sometimes late; catching up keeps emulated time, and with it the
 * sound, locked to the wall clock. After a long stall (the window was
 * being dragged, the host was busy) we skip ahead instead.
 */
void Abc80Machine::tick() {
  qint64 due = m_clock.elapsed() / FrameMilliseconds + 1;
  qint64 behind = due - m_framesRun;
  if (behind > 5) {
    m_framesRun = due - 1;
    behind = 1;
  }
  while (behind-- > 0) {
    frame();
    m_framesRun++;
  }
}

void Abc80Machine::stop() { m_timer.stop(); }

/*
 * One 20 ms frame: raise the NMI, then run the CPU for the number of
 * T-states the emulated clock produces in that time.
 */
void Abc80Machine::frame() {
  s_frameEnd += static_cast<uint64_t>(m_mhz * 1e6 * FrameMilliseconds / 1000.0);
  screen_frame();
  z80_nmi();
  m_halted = z80_run(true, m_halted);
  sound_sync();
}

/*
 * Scripted typing (the --type option): one key down, then up, every
 * 60 ms, which is well within what the ROM's keyboard handler expects.
 */
void Abc80Machine::typeText(const QString &text) {
  QByteArray latin = text.toLatin1();
  latin.replace("\\n", "\n");
  latin.replace("\\p", "\x01"); /* \p = pause one second */
  m_typing += latin;
  if (!m_typingKeyDown)
    QTimer::singleShot(500, this, &Abc80Machine::typeNext);
}

void Abc80Machine::typeNext() {
  if (m_typingKeyDown) {
    keyReleased();
    m_typingKeyDown = false;
    QTimer::singleShot(30, this, &Abc80Machine::typeNext);
    return;
  }
  if (m_typing.isEmpty())
    return;
  int c = static_cast<unsigned char>(m_typing.at(0));
  m_typing.remove(0, 1);
  if (c == 0x01) {
    QTimer::singleShot(1000, this, &Abc80Machine::typeNext);
    return;
  }
  if (c == '\n')
    c = 13;
  keyPressed(c & 0x7f);
  m_typingKeyDown = true;
  QTimer::singleShot(30, this, &Abc80Machine::typeNext);
}

void Abc80Machine::keyPressed(int code) { keyboard_down(code); }

void Abc80Machine::keyReleased() { keyboard_up(); }
