#pragma once
#include <QString>
#include <optional>
#include <utility>

namespace aas {
// Expected failures (I/O, network, bad input) are returned, not thrown.
template <class T>
class Result {
public:
    static Result ok(T v) { Result r; r.m_value = std::move(v); return r; }
    static Result fail(QString e) { Result r; r.m_error = std::move(e); return r; }
    explicit operator bool() const { return m_value.has_value(); }
    const T& value() const { return m_value.value(); }
    const QString& error() const { return m_error; }
private:
    std::optional<T> m_value;
    QString m_error;
};
}
