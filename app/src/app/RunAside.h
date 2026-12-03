#pragma once

#include <QObject>
#include <QThread>

#include <functional>
#include <memory>
#include <optional>

namespace app {

/// Runs @p work on a thread of its own and hands its result to @p done on the thread of
/// @p context, for work that blocks: key derivation, key generation, a security key's touch.
/// @p done is dropped when the context is gone by then; the thread still finishes and is freed.
///
/// @param context The object whose thread runs @p done and whose life bounds it.
/// @param work The blocking work; it must not touch widgets.
/// @param done Takes the result.
template <typename T>
void runAside(QObject *context, std::function<T()> work, std::function<void(T)> done)
{
    auto result = std::make_shared<std::optional<T>>();
    QThread *thread = QThread::create([work = std::move(work), result] { *result = work(); });
    QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    QObject::connect(thread, &QThread::finished, context,
                     [result, done = std::move(done)] { done(std::move(**result)); });
    thread->start();
}

} // namespace app
