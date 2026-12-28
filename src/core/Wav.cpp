#include "core/Wav.h"
#include <QFile>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace aas {
Result<Waveform> readWav(const QString& path) {
    using Out = Result<Waveform>;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return Out::fail(file.errorString());
    if (file.size() > 300 * 1024 * 1024) return Out::fail("WAV is larger than 300 MB");
    const QByteArray data = file.readAll();
    const auto* bytes = reinterpret_cast<const uchar*>(data.constData());
    if (data.size() < 12 || data.left(4) != "RIFF" || data.mid(8, 4) != "WAVE")
        return Out::fail("Not a WAV file");
    int format = 0, channels = 0, rate = 0, bits = 0;
    qsizetype start = 0, length = 0;
    for (qsizetype at = 12; at + 8 <= data.size();) {
        const qsizetype size = qFromLittleEndian<quint32>(bytes + at + 4), body = at + 8;
        const qsizetype available = std::min(size, data.size() - body);
        if (data.mid(at, 4) == "fmt " && available >= 16) {
            format = qFromLittleEndian<quint16>(bytes + body);
            channels = qFromLittleEndian<quint16>(bytes + body + 2);
            rate = int(qFromLittleEndian<quint32>(bytes + body + 4));
            bits = qFromLittleEndian<quint16>(bytes + body + 14);
            if (format == 0xFFFE && available >= 26) format = qFromLittleEndian<quint16>(bytes + body + 24);
        } else if (data.mid(at, 4) == "data") {
            start = body;
            length = available;
        }
        at = body + size + (size & 1);
    }
    const bool pcm = format == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
    if ((!pcm && !(format == 3 && bits == 32)) || channels < 1 || channels > 16
        || rate < 1000 || rate > 384000 || length <= 0)
        return Out::fail("Unsupported or damaged WAV");
    const int width = bits / 8;
    const qsizetype count = length / (width * channels);
    Waveform wave;
    wave.seconds = double(count) / rate;
    wave.peaks.assign(size_t(wave.seconds * Waveform::kPeaksPerSecond) + 1, 0);
    for (qsizetype i = 0; i < count; ++i) {
        float loudest = 0;
        for (int c = 0; c < channels; ++c) {
            const uchar* s = bytes + start + (i * channels + c) * width;
            float v;
            if (format == 3) v = qFromLittleEndian<float>(s);
            else if (bits == 8) v = (*s - 128) / 128.f;
            else {  // signed little-endian: align to the top of 32 bits
                quint32 u = 0;
                for (int b = 0; b < width; ++b) u |= quint32(s[b]) << (8 * (b + 4 - width));
                v = float(qint32(u) / 2147483648.0);
            }
            if (std::isfinite(v)) loudest = std::max(loudest, std::min(std::abs(v), 1.f));
        }
        float& peak = wave.peaks[size_t(i * Waveform::kPeaksPerSecond / rate)];
        peak = std::max(peak, loudest);
    }
    return Out::ok(std::move(wave));
}
}
