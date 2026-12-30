#pragma once
#include "core/Result.h"
#include <QImage>
#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>

namespace aas::ai {
struct ImageRequest {
    QString prompt, apiKey;
    QString model = "gemini-3.1-flash-image";
    QString aspect = "1:1";
    QUrl base{"https://generativelanguage.googleapis.com/v1beta/"};
    int timeoutMs = 180000;
    QList<QImage> references;  // uploaded with the prompt, at most kMaxReferences
    static constexpr int kMaxReferences = 4;
};
// Asynchronous; abort() the reply to cancel. Returns nullptr for an unsafe address.
QNetworkReply* requestImage(QNetworkAccessManager& network, const ImageRequest& request);
Result<QImage> readImage(QNetworkReply& reply);  // call once the reply has finished

struct SpeechRequest {
    QString text, style, apiKey;  // text is spoken verbatim; style only shapes delivery
    QString voice = "Kore";
    QString model = "gemini-3.8-flash-tts";
    QUrl base{"https://generativelanguage.googleapis.com/v1beta/"};
    int timeoutMs = 180000;
};
QNetworkReply* requestSpeech(QNetworkAccessManager& network, const SpeechRequest& request);
Result<QByteArray> readSpeech(QNetworkReply& reply);  // the bytes of a WAV file

struct StoryboardRequest {
    QString script, apiKey;
    bool fromIdea = false;  // invent a storyboard from a short idea
    QString model = "gemini-3.8-flash";
    QUrl base{"https://generativelanguage.googleapis.com/v1beta/"};
    int timeoutMs = 300000;
};
QNetworkReply* requestStoryboard(QNetworkAccessManager& network, const StoryboardRequest& request);
Result<QJsonArray> readStoryboard(QNetworkReply& reply);  // one object per panel

// Free of charge: which models this key can use. Names come without "models/".
QNetworkReply* requestModels(QNetworkAccessManager& network, const QString& apiKey,
                             const QUrl& base = QUrl("https://generativelanguage.googleapis.com/v1beta/"));
Result<QStringList> readModels(QNetworkReply& reply);

// Windows Credential Manager. Elsewhere only the GEMINI_API_KEY variable is read.
QString loadKey();
bool storeKey(const QString& key);
}
