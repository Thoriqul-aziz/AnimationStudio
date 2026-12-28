#pragma once
#include "core/Result.h"
#include <QImage>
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

// Windows Credential Manager. Elsewhere only the GEMINI_API_KEY variable is read.
QString loadKey();
bool storeKey(const QString& key);
}
