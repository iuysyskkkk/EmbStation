#ifndef ASYNCFILEWRITER_H
#define ASYNCFILEWRITER_H

#include <QByteArray>
#include <QFile>
#include <QString>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

// Lightweight dedicated background file writer for high-throughput session auto-save logs.
// Keeps all OS WriteFile/FlushFileBuffers calls completely off the Qt GUI thread so
// Windows Defender / OneDrive / slow storage never stalls 60 FPS UI rendering.
class AsyncFileWriter
{
public:
    AsyncFileWriter() = default;
    ~AsyncFileWriter() { close(); }

    AsyncFileWriter(const AsyncFileWriter &) = delete;
    AsyncFileWriter &operator=(const AsyncFileWriter &) = delete;

    bool open(const QString &filePath,
              const QByteArray &initialHeader = QByteArray(),
              bool textMode = true,
              QString *errorOut = nullptr)
    {
        close();

        m_file.setFileName(filePath);
        const QIODevice::OpenMode mode = textMode
            ? (QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)
            : (QIODevice::WriteOnly | QIODevice::Append);
        if (!m_file.open(mode)) {
            if (errorOut)
                *errorOut = m_file.errorString();
            return false;
        }

        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_pending.clear();
            if (!initialHeader.isEmpty())
                m_pending.append(initialHeader);
            m_stop = false;
        }
        m_open.store(true, std::memory_order_release);
        m_thread = std::thread(&AsyncFileWriter::workerLoop, this);
        return true;
    }

    bool isOpen() const { return m_open.load(std::memory_order_acquire); }

    void write(const QByteArray &bytes)
    {
        if (!m_open.load(std::memory_order_acquire) || bytes.isEmpty())
            return;
        constexpr qsizetype kMaxQueuedBytes = 16 * 1024 * 1024;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            if (m_stop)
                return;
            if (m_pending.size() + bytes.size() <= kMaxQueuedBytes)
                m_pending.append(bytes);
        }
        m_cv.notify_one();
    }

    void close()
    {
        const bool wasOpen = m_open.exchange(false, std::memory_order_acq_rel);
        if (!wasOpen && !m_thread.joinable())
            return;
        {
            std::lock_guard<std::mutex> lk(m_mutex);
            m_stop = true;
        }
        m_cv.notify_one();
        if (m_thread.joinable())
            m_thread.join();
    }

private:
    void workerLoop()
    {
        bool dirty = false;
        auto lastFlush = std::chrono::steady_clock::now();
        QByteArray chunk;

        for (;;) {
            chunk.clear();
            bool shouldExit = false;
            bool timedOut = false;

            {
                std::unique_lock<std::mutex> lk(m_mutex);
                if (m_pending.isEmpty() && !m_stop) {
                    const bool woken = m_cv.wait_for(
                        lk,
                        std::chrono::milliseconds(1000),
                        [this]() { return m_stop || !m_pending.isEmpty(); });
                    timedOut = !woken;
                }
                if (!m_pending.isEmpty())
                    chunk.swap(m_pending);
                shouldExit = m_stop && m_pending.isEmpty();
            }

            if (!chunk.isEmpty() && m_file.isOpen()) {
                m_file.write(chunk);
                dirty = true;
            }

            const auto now = std::chrono::steady_clock::now();
            if (dirty && m_file.isOpen()
                && (timedOut || shouldExit
                    || std::chrono::duration_cast<std::chrono::milliseconds>(now - lastFlush).count() >= 1000)) {
                m_file.flush();
                dirty = false;
                lastFlush = now;
            }

            if (shouldExit)
                break;
        }

        if (m_file.isOpen()) {
            if (dirty)
                m_file.flush();
            m_file.close();
        }
    }

    QFile m_file;
    std::mutex m_mutex;
    std::condition_variable m_cv;
    QByteArray m_pending;
    bool m_stop = false;
    std::atomic<bool> m_open{false};
    std::thread m_thread;
};

#endif // ASYNCFILEWRITER_H
