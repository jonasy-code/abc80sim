/*
 * Qt audio output for the emulated SN76477 sound generator.
 *
 * Audio is rendered on the emulator side in emulated time: every write
 * to the sound port is time stamped with the Z80 T-state counter, and
 * the generator is run up to that moment before the register changes.
 * At the end of each 20 ms frame the rendered samples are pushed to the
 * audio device, which keeps a short queue (about 60 ms) so that timer
 * jitter does not cause gaps.
 */
#ifndef ABC80AUDIO_H
#define ABC80AUDIO_H

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QVector>

class QAudioSink;
class QFile;
class QIODevice;

class Abc80Audio : public QObject {
  Q_OBJECT

public:
  explicit Abc80Audio(QObject *parent = nullptr);
  ~Abc80Audio() override;

  bool isAvailable() const { return m_out != nullptr; }

  /* Emulated CPU clock, used to convert T-states to samples. */
  void setClockMHz(double mhz);

  /* The Z80 wrote to the sound port (through the C hook sound_out). */
  void write(int value, quint64 tstate);

  /* The CPU has finished a frame (through the C hook sound_sync). */
  void endFrame(quint64 tstate);

private:
  void renderTo(quint64 tstate);
  void renderSamples(int n);
  void push();
  void debugReport();

  QAudioSink *m_sink;
  QIODevice *m_out;
  double m_samplesPerTState;
  quint64 m_lastT;
  double m_fraction;
  QVector<qint16> m_pending;

  /* Diagnostics: ABC80_AUDIO_DEBUG=1 and ABC80_AUDIO_DUMP=file.raw */
  bool m_debug;
  QFile *m_dump;
  QElapsedTimer m_debugClock;
  qint64 m_padded, m_dropped, m_writes;
};

#endif /* ABC80AUDIO_H */
