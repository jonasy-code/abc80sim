/*
 * Drives the emulated ABC80: loads ROMs, runs the Z80 in time slices
 * from the Qt event loop and feeds it keyboard input.
 */
#ifndef ABC80MACHINE_H
#define ABC80MACHINE_H

#include <QElapsedTimer>
#include <QObject>
#include <QString>
#include <QTimer>

class Abc80Machine : public QObject {
  Q_OBJECT

public:
  /*
   * The ABC80 raised a non maskable interrupt every 20 ms (50 Hz)
   * from the video circuitry. Each frame the Z80 core runs until
   * it has consumed the number of T-states a 3 MHz clock produces
   * in 20 ms.
   */
  static const int FrameMilliseconds = 20;
  static constexpr double DefaultClockMHz = 3.0;

  explicit Abc80Machine(QObject *parent = nullptr);

  /* Emulated CPU clock. */
  void setClockMHz(double mhz);
  double clockMHz() const { return m_mhz; }

  /* Load a raw 16K ROM image (the BASIC interpreter) at address 0. */
  bool loadBinary(const QString &path, QString *error);
  /* Load an Intel-hex file into memory. */
  bool loadHex(const QString &path, QString *error);

  /* Restart the machine: reload the ROM images loaded so far, then reset
     the CPU, interrupts, I/O and sound. RAM is otherwise left alone. */
  void reset();
  void start();
  void stop();

  /* Feed keystrokes to the emulated keyboard as if typed; "\n" is Return. */
  void typeText(const QString &text);

public slots:
  void keyPressed(int code);
  void keyReleased();

private slots:
  void tick();
  void typeNext();

private:
  bool applyBinary(const QString &path, QString *error);
  bool applyHex(const QString &path, QString *error);

  void frame();

  QTimer m_timer;
  QElapsedTimer m_clock; /* Wall clock the emulation is locked to */
  qint64 m_framesRun = 0;
  double m_mhz;
  bool m_halted;
  QByteArray m_typing;
  bool m_typingKeyDown;
  QStringList
      m_images; /* ROM images to reload on reset ("B:" or "H:" + path) */
};

#endif /* ABC80MACHINE_H */
