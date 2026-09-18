#include "abc80audio.h"

#include <QAudioFormat>
#include <QAudioSink>
#include <QMediaDevices>

#include <cstdio>

extern "C" {
#include "screen.h"
#include "sound.h"
}

static Abc80Audio *s_audio = nullptr;

extern "C" void sound_out(int value)
{
    if (s_audio)
        s_audio->write(value);
}

Abc80Audio::Abc80Audio(QObject *parent)
    : QObject(parent), m_source(this), m_sink(nullptr)
{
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
    /* Keep the buffer short so sound effects follow the game closely. */
    m_sink->setBufferSize(SOUND_SAMPLE_RATE * 2 / 20);     /* 50 ms */

    m_source.open(QIODevice::ReadOnly);
    m_sink->start(&m_source);
    if (m_sink->error() != QAudio::NoError) {
        std::fprintf(stderr, "ABC80: could not start audio, sound disabled\n");
        delete m_sink;
        m_sink = nullptr;
        return;
    }

    s_audio = this;
}

Abc80Audio::~Abc80Audio()
{
    if (s_audio == this)
        s_audio = nullptr;
    if (m_sink)
        m_sink->stop();
}

void Abc80Audio::write(int value)
{
    QMutexLocker lock(&m_mutex);
    sound_write(static_cast<uint8_t>(value));
}

qint64 Abc80Audio::Source::bytesAvailable() const
{
    /* We can always produce more samples. */
    return SOUND_SAMPLE_RATE * 2 + QIODevice::bytesAvailable();
}

qint64 Abc80Audio::Source::readData(char *data, qint64 maxlen)
{
    int nsamples = static_cast<int>(maxlen / sizeof(int16_t));
    if (nsamples <= 0)
        return 0;

    QMutexLocker lock(&m_owner->m_mutex);
    sound_render(reinterpret_cast<int16_t *>(data), nsamples);
    return nsamples * sizeof(int16_t);
}
