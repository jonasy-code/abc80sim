/*
 * Qt audio output for the emulated SN76477 sound generator.
 */
#ifndef ABC80AUDIO_H
#define ABC80AUDIO_H

#include <QIODevice>
#include <QMutex>
#include <QObject>

class QAudioSink;

class Abc80Audio : public QObject
{
    Q_OBJECT

public:
    explicit Abc80Audio(QObject *parent = nullptr);
    ~Abc80Audio() override;

    bool isAvailable() const { return m_sink != nullptr; }

    /* Called (through the C hook sound_out) when the Z80 writes port 6. */
    void write(int value);

private:
    class Source : public QIODevice
    {
    public:
        explicit Source(Abc80Audio *owner) : m_owner(owner) {}
        bool isSequential() const override { return true; }
        qint64 bytesAvailable() const override;
    protected:
        qint64 readData(char *data, qint64 maxlen) override;
        qint64 writeData(const char *, qint64) override { return -1; }
    private:
        Abc80Audio *m_owner;
    };

    QMutex      m_mutex;
    Source      m_source;
    QAudioSink *m_sink;
};

#endif /* ABC80AUDIO_H */
