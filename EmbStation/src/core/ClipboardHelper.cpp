#include "ClipboardHelper.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QUrl>

ClipboardHelper::ClipboardHelper(QObject *parent)
    : QObject(parent)
{
}

void ClipboardHelper::copyText(const QString &text) const
{
    if (auto *cb = QGuiApplication::clipboard())
        cb->setText(text);
}

QString ClipboardHelper::pasteText() const
{
    if (auto *cb = QGuiApplication::clipboard())
        return cb->text();
    return QString();
}

QString ClipboardHelper::urlToLocalPath(const QString &urlOrPath) const
{
    const QString trimmed = urlOrPath.trimmed();
    if (trimmed.isEmpty())
        return QString();

    const QUrl url(trimmed);
    if (url.isLocalFile())
        return url.toLocalFile();
    return trimmed;
}
