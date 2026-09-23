#include "abc80audio.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QFile>
#include <QMediaDevices>

#include <cstdio>

extern "C" {
#include "screen.h"
#include "sound.h"
#include "z80.h"
}

/* Device buffer, and the queue depth we steer towards, in samples */
static const int BufferSamples = SOUND_SAMPLE_RATE * 150 / 1000; /* 150 ms */
static const int TargetSamples = SOUND_SAMPLE_RATE * 60 / 1000;  /*  60 ms */
static const int LowSamples = SOUND_SAMPLE_RATE * 25 / 1000;     /*  25 ms */
static const int HighSamples = SOUND_SAMPLE_RATE * 110 / 1000;   /* 110 ms */

/* Never render more than this in one go (e.g. after the machine paused) */
static const int MaxGapSamples = SOUND_SAMPLE_RATE / 5; /* 200 ms */

static Abc80Audio *s_audio = nullptr;

extern "C" void sound_out(int value) {
  if (s_audio)
    s_audio->write(value, TSTATE);
  else
    sound_write(static_cast<uint8_t>(value));
}

extern "C" void sound_sync(void) {
  if (s_audio)
    s_audio->endFrame(TSTATE);
}

Abc80Audio::Abc80Audio(QObject *parent)
    : QObject(parent), m_sink(nullptr), m_out(nullptr),
      m_samplesPerTState(SOUND_SAMPLE_RATE / 3.0e6), m_lastT(0),
      m_fraction(0.0), m_debug(qEnvironmentVariableIsSet("ABC80_AUDIO_DEBUG")),
      m_dump(nullptr), m_padded(0), m_dropped(0), m_writes(0) {
  sound_reset();

  QAudioFormat format;
  format.setSampleRate(SOUND_SAMPLE_RATE);
  format.setChannelCount(1);
  format.setSampleFormat(QAudioFormat::Int16);

  QAudioDevice device = QMediaDevices::defaultAudioOutput();
  if (device.isNull()) {
    std::fprintf(stderr, "ABC80: no audio output device, sound disabled\n");
    return;
  }
  if (!device.isFormatSupported(format)) {
    std::fprintf(stderr, "ABC80: audio format not supported, sound disabled\n");
    return;
  }

  m_sink = new QAudioSink(device, format, this);
  m_sink->setBufferSize(BufferSamples * sizeof(qint16));
  m_out = m_sink->start(); /* Push mode: we write, the device plays */
  if (!m_out || m_sink->error() != QAudio::NoError) {
    std::fprintf(stderr, "ABC80: could not start audio, sound disabled\n");
    delete m_sink;
    m_sink = nullptr;
    m_out = nullptr;
    return;
  }

  QByteArray dumpPath = qgetenv("ABC80_AUDIO_DUMP");
  if (!dumpPath.isEmpty()) {
    m_dump = new QFile(QString::fromLocal8Bit(dumpPath), this);
    if (!m_dump->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      delete m_dump;
      m_dump = nullptr;
    }
  }
  m_debugClock.start();
  s_audio = this;
}

Abc80Audio::~Abc80Audio() {
  if (s_audio == this)
    s_audio = nullptr;
  if (m_sink)
    m_sink->stop();
}

void Abc80Audio::setClockMHz(double mhz) {
  if (mhz > 0.0)
    m_samplesPerTState = SOUND_SAMPLE_RATE / (mhz * 1e6);
}

/* Run the generator with its current register value for n samples */
void Abc80Audio::renderSamples(int n) {
  if (n <= 0)
    return;
  int old = m_pending.size();
  m_pending.resize(old + n);
  sound_render(m_pending.data() + old, n);
}

/* Render everything from the last rendered moment up to tstate */
void Abc80Audio::renderTo(quint64 tstate) {
  if (tstate <= m_lastT) {
    m_lastT = tstate; /* Machine reset or first call */
    return;
  }
  double exact = (tstate - m_lastT) * m_samplesPerTState + m_fraction;
  m_lastT = tstate;
  if (exact > MaxGapSamples) {
    m_fraction = 0.0;
    renderSamples(MaxGapSamples);
    return;
  }
  int n = static_cast<int>(exact);
  m_fraction = exact - n;
  renderSamples(n);
}

void Abc80Audio::write(int value, quint64 tstate) {
  if (m_out)
    renderTo(tstate);
  sound_write(static_cast<uint8_t>(value));
  m_writes++;
}

void Abc80Audio::endFrame(quint64 tstate) {
  if (!m_out)
    return;
  renderTo(tstate);
  push();
  if (m_debug && m_debugClock.elapsed() >= 1000)
    debugReport();
}

/*
 * Hand the frame's samples to the device, steering the queue towards
 * TargetSamples: if it is about to run dry (the emulator was late) we
 * extend the sound a little, if it has grown (the emulator ran ahead)
 * we drop a little. Both are rare when the machine keeps real time.
 */
void Abc80Audio::push() {
  int queued = int((m_sink->bufferSize() - m_sink->bytesFree()) / 2);
  int total = queued + m_pending.size();

  if (total < LowSamples) {
    int extra = TargetSamples - total;
    renderSamples(extra);
    m_padded += extra;
  } else if (total > HighSamples) {
    int excess = qMin(int(m_pending.size()), total - TargetSamples);
    m_pending.remove(0, excess);
    m_dropped += excess;
  }

  const char *data = reinterpret_cast<const char *>(m_pending.constData());
  qint64 bytes = m_pending.size() * qint64(sizeof(qint16));
  qint64 written = m_out->write(data, bytes);
  if (written < 0)
    written = 0;
  if (m_dump)
    m_dump->write(data, written);
  m_dropped += (bytes - written) / 2;
  m_pending.clear();
}

void Abc80Audio::debugReport() {
  int queued = int((m_sink->bufferSize() - m_sink->bytesFree()) / 2);
  std::fprintf(stderr,
               "audio: queued %5.1f ms, padded %5.1f ms, dropped %5.1f ms, "
               "%lld port writes\n",
               queued * 1000.0 / SOUND_SAMPLE_RATE,
               m_padded * 1000.0 / SOUND_SAMPLE_RATE,
               m_dropped * 1000.0 / SOUND_SAMPLE_RATE, (long long)m_writes);
  m_padded = m_dropped = m_writes = 0;
  m_debugClock.restart();
}
