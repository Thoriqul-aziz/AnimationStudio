#include "ai/GoogleImage.h"
#include <QBuffer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <wincred.h>
#endif

namespace aas::ai {
namespace {
QNetworkReply* post(QNetworkAccessManager& network, const QUrl& base, const QString& model,
                    const QString& key, int timeoutMs, const QJsonObject& body) {
    const QUrl url = base.resolved(QUrl("models/" + QString::fromLatin1(QUrl::toPercentEncoding(model))
                                        + ":generateContent"));
    if (url.scheme() != "https" && url.host() != "127.0.0.1") return nullptr;
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("x-goog-api-key", key.toUtf8());  // never in the URL
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(timeoutMs);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    return network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
}

Result<QJsonObject> readResponse(QNetworkReply& reply) {
    using Out = Result<QJsonObject>;
    if (reply.error() == QNetworkReply::OperationCanceledError) return Out::fail("Cancelled, or Google did not answer in time");
    const auto root = QJsonDocument::fromJson(reply.read(64 * 1024 * 1024)).object();
    const int status = reply.attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (reply.error() != QNetworkReply::NoError || status != 200) {
        const auto message = root["error"].toObject()["message"].toString();
        return Out::fail(QString("Request failed (%1): %2").arg(status)
                             .arg(message.isEmpty() ? reply.errorString() : message.left(500)));
    }
    return Out::ok(root);
}
}
QNetworkReply* requestImage(QNetworkAccessManager& network, const ImageRequest& r) {
    QJsonArray parts{QJsonObject{{"text", r.prompt}}};
    for (const auto& reference : r.references.mid(0, ImageRequest::kMaxReferences)) {
        QImage image = reference;
        if (std::max(image.width(), image.height()) > 1536)  // keep uploads small
            image = image.scaled(1536, 1536, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        parts.append(QJsonObject{{"inlineData", QJsonObject{{"mimeType", "image/png"},
                                                             {"data", QString::fromLatin1(png.toBase64())}}}});
    }
    const QJsonObject body{
        {"contents", QJsonArray{QJsonObject{{"parts", parts}}}},
        {"generationConfig", QJsonObject{{"responseModalities", QJsonArray{"TEXT", "IMAGE"}},
                                         {"imageConfig", QJsonObject{{"aspectRatio", r.aspect}}}}}};
    return post(network, r.base, r.model, r.apiKey, r.timeoutMs, body);
}

QNetworkReply* requestSpeech(QNetworkAccessManager& network, const SpeechRequest& r) {
    QJsonObject part{{"text", r.text}};
    if (!r.style.isEmpty()) part["speech_metadata"] = QJsonObject{{"style", r.style}};
    const QJsonObject body{
        {"contents", QJsonArray{QJsonObject{{"role", "user"}, {"parts", QJsonArray{part}}}}},
        {"generationConfig", QJsonObject{{"responseModalities", QJsonArray{"AUDIO"}},
            {"speechConfig", QJsonObject{{"voiceConfig", QJsonObject{{"voice", r.voice}}}}}}}};
    return post(network, r.base, r.model, r.apiKey, r.timeoutMs, body);
}

QNetworkReply* requestModels(QNetworkAccessManager& network, const QString& apiKey, const QUrl& base) {
    const QUrl url = base.resolved(QUrl("models?pageSize=1000"));
    if (url.scheme() != "https" && url.host() != "127.0.0.1") return nullptr;
    QNetworkRequest request(url);
    request.setRawHeader("x-goog-api-key", apiKey.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(30000);
    return network.get(request);
}

Result<QStringList> readModels(QNetworkReply& reply) {
    using Out = Result<QStringList>;
    const auto response = readResponse(reply);
    if (!response) return Out::fail(response.error());
    QStringList names;
    for (const auto& value : response.value()["models"].toArray())
        names << value.toObject()["name"].toString().section('/', -1);
    if (names.isEmpty()) return Out::fail("Google returned no models for this key");
    return Out::ok(names);
}

// Raw 16-bit mono samples get a WAV header so that they can be played and saved.
static QByteArray wavFromPcm(const QByteArray& pcm, int rate) {
    const auto number = [](quint32 v, int bytes) {
        QByteArray out;
        for (int i = 0; i < bytes; ++i) out.append(char(v >> (8 * i)));
        return out;
    };
    return "RIFF" + number(36 + pcm.size(), 4) + "WAVEfmt " + number(16, 4) + number(1, 2) + number(1, 2)
        + number(rate, 4) + number(rate * 2, 4) + number(2, 2) + number(16, 2) + "data" + number(pcm.size(), 4) + pcm;
}

Result<QByteArray> readSpeech(QNetworkReply& reply) {
    using Out = Result<QByteArray>;
    const auto response = readResponse(reply);
    if (!response) return Out::fail(response.error());
    const auto parts = response.value()["candidates"].toArray().at(0).toObject()["content"].toObject()["parts"];
    for (const auto& value : parts.toArray()) {
        const auto inline_ = value.toObject()["inlineData"].toObject();
        const auto data = QByteArray::fromBase64(inline_["data"].toString().toLatin1());
        if (data.startsWith("RIFF")) return Out::ok(data);
        const auto type = inline_["mimeType"].toString().toLower();
        if (!data.isEmpty() && (type.startsWith("audio/l16") || type.startsWith("audio/pcm"))) {
            const int rate = type.section("rate=", 1).section(';', 0, 0).toInt();
            return Out::ok(wavFromPcm(data, rate > 0 ? rate : 24000));
        }
    }
    return Out::fail("No WAV audio came back");
}

QNetworkReply* requestStoryboard(QNetworkAccessManager& network, const StoryboardRequest& r) {
    QJsonObject properties;
    for (const char* name : {"title", "location", "characters", "action", "dialogue", "camera", "imagePrompt"})
        properties[name] = QJsonObject{{"type", "STRING"}};
    properties["seconds"] = QJsonObject{{"type", "NUMBER"}};
    const QJsonObject schema{{"type", "ARRAY"}, {"items", QJsonObject{{"type", "OBJECT"},
        {"properties", properties}, {"required", QJsonArray::fromStringList(properties.keys())}}}};
    const QString instructions = r.fromIdea
        ? QString("Invent a short animated story from the idea below and return it as storyboard panels in order. "
                  "Keep character and location names consistent. imagePrompt describes one illustration. "
                  "Write in the idea's language.\n\nIDEA:\n")
        : QString("Break this script into storyboard panels in order. Copy dialogue exactly. "
        "Keep character and location names consistent. imagePrompt describes one illustration. "
        "Write in the script's language.\n\nSCRIPT:\n");
    QJsonObject config{{"responseMimeType", "application/json"}, {"responseSchema", schema}};
    if (r.model.startsWith("gemini-3"))  // answers sooner
        config["thinkingConfig"] = QJsonObject{{"thinkingLevel", "low"}};
    const QJsonObject body{
        {"contents", QJsonArray{QJsonObject{{"parts", QJsonArray{QJsonObject{{"text", instructions + r.script}}}}}}},
        {"generationConfig", config}};
    return post(network, r.base, r.model, r.apiKey, r.timeoutMs, body);
}

Result<QJsonArray> readStoryboard(QNetworkReply& reply) {
    using Out = Result<QJsonArray>;
    const auto response = readResponse(reply);
    if (!response) return Out::fail(response.error());
    const auto candidate = response.value()["candidates"].toArray().at(0).toObject();
    QString text;
    for (const auto& value : candidate["content"].toObject()["parts"].toArray())
        if (!value.toObject()["thought"].toBool()) text += value.toObject()["text"].toString();
    const auto document = QJsonDocument::fromJson(text.toUtf8());
    if (!document.isArray() || document.array().isEmpty())
        return Out::fail("No usable panels came back. " + candidate["finishReason"].toString());
    return Out::ok(document.array());
}

Result<QImage> readImage(QNetworkReply& reply) {
    using Out = Result<QImage>;
    const auto response = readResponse(reply);
    if (!response) return Out::fail(response.error());
    const auto root = response.value();
    const auto candidate = root["candidates"].toArray().at(0).toObject();
    for (const auto& value : candidate["content"].toObject()["parts"].toArray()) {
        const auto part = value.toObject();
        if (part["thought"].toBool()) continue;  // interim drafts
        const auto inline_ = part["inlineData"].toObject();
        if (inline_.isEmpty()) continue;
        QImage image;
        if (image.loadFromData(QByteArray::fromBase64(inline_["data"].toString().toLatin1())))
            return Out::ok(image);
    }
    const auto reason = root["promptFeedback"].toObject()["blockReason"].toString(candidate["finishReason"].toString());
    return Out::fail("No image came back. " + reason);
}

#ifdef Q_OS_WIN
static const wchar_t* kTarget = L"AIAnimationStudio/GoogleApiKey";
QString loadKey() {
    PCREDENTIALW credential = nullptr;
    if (!CredReadW(kTarget, CRED_TYPE_GENERIC, 0, &credential)) return qEnvironmentVariable("GEMINI_API_KEY");
    const auto key = QString::fromUtf8(reinterpret_cast<const char*>(credential->CredentialBlob),
                                       int(credential->CredentialBlobSize));
    CredFree(credential);
    return key;
}
bool storeKey(const QString& key) {
    if (key.isEmpty()) return CredDeleteW(kTarget, CRED_TYPE_GENERIC, 0);
    QByteArray bytes = key.toUtf8();
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<wchar_t*>(kTarget);
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(bytes.data());
    credential.CredentialBlobSize = DWORD(bytes.size());
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0);
}
#else
QString loadKey() { return qEnvironmentVariable("GEMINI_API_KEY"); }
bool storeKey(const QString&) { return false; }  // no plain-text fallback
#endif
}
