#include "NativeFileDrag.h"

#include <QDir>
#include <QFileInfo>
#include <QUuid>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>

#include <atomic>
#include <cstring>

namespace {

// Lightweight Win32 IStream backed by a temporary file on disk.
// Automatically deletes the temp file when Windows Explorer finishes reading and calls Release().
class TempFileIStream final : public IStream
{
public:
    TempFileIStream(HANDLE hFile, const QString &tempPath)
        : m_hFile(hFile)
        , m_tempPath(tempPath)
    {
    }

    ~TempFileIStream()
    {
        if (m_hFile && m_hFile != INVALID_HANDLE_VALUE)
            CloseHandle(m_hFile);
        if (!m_tempPath.isEmpty())
            DeleteFileW(reinterpret_cast<LPCWSTR>(m_tempPath.utf16()));
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ISequentialStream) || IsEqualIID(riid, IID_IStream)) {
            *ppv = static_cast<IStream *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG c = --m_refCount;
        if (c == 0)
            delete this;
        return static_cast<ULONG>(c);
    }

    HRESULT STDMETHODCALLTYPE Read(void *pv, ULONG cb, ULONG *pcbRead) override
    {
        if (!pv)
            return STG_E_INVALIDPOINTER;
        DWORD readNow = 0;
        if (!ReadFile(m_hFile, pv, cb, &readNow, nullptr))
            return HRESULT_FROM_WIN32(GetLastError());
        if (pcbRead)
            *pcbRead = readNow;
        return (readNow == cb) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Write(const void *, ULONG, ULONG *) override { return STG_E_ACCESSDENIED; }

    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER *plibNewPosition) override
    {
        DWORD moveMethod = FILE_BEGIN;
        if (dwOrigin == STREAM_SEEK_CUR)
            moveMethod = FILE_CURRENT;
        else if (dwOrigin == STREAM_SEEK_END)
            moveMethod = FILE_END;

        LARGE_INTEGER newPos{};
        if (!SetFilePointerEx(m_hFile, dlibMove, &newPos, moveMethod))
            return HRESULT_FROM_WIN32(GetLastError());
        if (plibNewPosition)
            plibNewPosition->QuadPart = static_cast<ULONGLONG>(newPos.QuadPart);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE CopyTo(IStream *pstm, ULARGE_INTEGER cb, ULARGE_INTEGER *pcbRead, ULARGE_INTEGER *pcbWritten) override
    {
        if (!pstm)
            return STG_E_INVALIDPOINTER;
        BYTE buf[65536];
        ULONGLONG remaining = cb.QuadPart;
        ULONGLONG totalRead = 0;
        ULONGLONG totalWritten = 0;
        while (remaining > 0) {
            const ULONG chunk = static_cast<ULONG>(qMin<ULONGLONG>(remaining, sizeof(buf)));
            ULONG got = 0;
            HRESULT hr = Read(buf, chunk, &got);
            if (FAILED(hr))
                return hr;
            if (got == 0)
                break;
            totalRead += got;
            ULONG wrote = 0;
            hr = pstm->Write(buf, got, &wrote);
            if (FAILED(hr))
                return hr;
            totalWritten += wrote;
            remaining -= got;
        }
        if (pcbRead)
            pcbRead->QuadPart = totalRead;
        if (pcbWritten)
            pcbWritten->QuadPart = totalWritten;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE Stat(STATSTG *pstatstg, DWORD) override
    {
        if (!pstatstg)
            return STG_E_INVALIDPOINTER;
        ZeroMemory(pstatstg, sizeof(STATSTG));
        pstatstg->type = STGTY_STREAM;
        LARGE_INTEGER sz{};
        if (GetFileSizeEx(m_hFile, &sz))
            pstatstg->cbSize.QuadPart = static_cast<ULONGLONG>(sz.QuadPart);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IStream **) override { return E_NOTIMPL; }

private:
    std::atomic<LONG> m_refCount{ 1 };
    HANDLE m_hFile = INVALID_HANDLE_VALUE;
    QString m_tempPath;
};

class SimpleEnumFormatEtc final : public IEnumFORMATETC
{
public:
    SimpleEnumFormatEtc(const FORMATETC *fmts, ULONG count, ULONG index = 0)
        : m_count(count)
        , m_index(index)
    {
        m_fmts = new FORMATETC[count];
        std::memcpy(m_fmts, fmts, sizeof(FORMATETC) * count);
    }

    ~SimpleEnumFormatEtc() { delete[] m_fmts; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumFORMATETC)) {
            *ppv = static_cast<IEnumFORMATETC *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG c = --m_refCount;
        if (c == 0)
            delete this;
        return static_cast<ULONG>(c);
    }

    HRESULT STDMETHODCALLTYPE Next(ULONG celt, FORMATETC *rgelt, ULONG *pceltFetched) override
    {
        if (!rgelt)
            return E_POINTER;
        ULONG copied = 0;
        while (copied < celt && m_index < m_count) {
            rgelt[copied] = m_fmts[m_index];
            ++copied;
            ++m_index;
        }
        if (pceltFetched)
            *pceltFetched = copied;
        return (copied == celt) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override
    {
        m_index = qMin(m_count, m_index + celt);
        return (m_index < m_count) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Reset() override
    {
        m_index = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC **ppenum) override
    {
        if (!ppenum)
            return E_POINTER;
        *ppenum = new SimpleEnumFormatEtc(m_fmts, m_count, m_index);
        return S_OK;
    }

private:
    std::atomic<LONG> m_refCount{ 1 };
    FORMATETC *m_fmts = nullptr;
    ULONG m_count = 0;
    ULONG m_index = 0;
};

class SimpleDropSource final : public IDropSource
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDropSource)) {
            *ppv = static_cast<IDropSource *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG c = --m_refCount;
        if (c == 0)
            delete this;
        return static_cast<ULONG>(c);
    }

    HRESULT STDMETHODCALLTYPE QueryContinueDrag(BOOL fEscapePressed, DWORD grfKeyState) override
    {
        if (fEscapePressed)
            return DRAGDROP_S_CANCEL;
        if ((grfKeyState & MK_LBUTTON) == 0)
            return DRAGDROP_S_DROP;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GiveFeedback(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

private:
    std::atomic<LONG> m_refCount{ 1 };
};

class VirtualFileDataObject final : public IDataObject
{
public:
    VirtualFileDataObject(const QString &fileName,
                          qint64 fileSizeBytes,
                          const NativeFileDrag::FetchFileCallback &fetchCb)
        : m_fileName(fileName)
        , m_fileSize(qMax<qint64>(0, fileSizeBytes))
        , m_fetchCb(fetchCb)
    {
        m_cfFileGroupDesc = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
        m_cfFileContents = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILECONTENTS));

        m_formats[0] = FORMATETC{ m_cfFileGroupDesc, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
        m_formats[1] = FORMATETC{ m_cfFileContents, nullptr, DVASPECT_CONTENT, 0, TYMED_ISTREAM };
    }

    bool hadFetchError() const { return !m_lastError.isEmpty(); }
    QString lastError() const { return m_lastError; }
    bool wasDroppedAndFetched() const { return m_fetchedOk; }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDataObject)) {
            *ppv = static_cast<IDataObject *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG c = --m_refCount;
        if (c == 0)
            delete this;
        return static_cast<ULONG>(c);
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *pformatetcIn, STGMEDIUM *pmedium) override
    {
        if (!pformatetcIn || !pmedium)
            return E_POINTER;
        ZeroMemory(pmedium, sizeof(STGMEDIUM));

        if (pformatetcIn->cfFormat == m_cfFileGroupDesc && (pformatetcIn->tymed & TYMED_HGLOBAL)) {
            HGLOBAL hMem = GlobalAlloc(GHND, sizeof(FILEGROUPDESCRIPTORW));
            if (!hMem)
                return E_OUTOFMEMORY;
            auto *fgd = static_cast<FILEGROUPDESCRIPTORW *>(GlobalLock(hMem));
            fgd->cItems = 1;
            FILEDESCRIPTORW &fd = fgd->fgd[0];
            fd.dwFlags = FD_FILESIZE | FD_ATTRIBUTES | FD_PROGRESSUI;
            fd.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
            fd.nFileSizeHigh = static_cast<DWORD>(static_cast<quint64>(m_fileSize) >> 32);
            fd.nFileSizeLow = static_cast<DWORD>(static_cast<quint64>(m_fileSize) & 0xFFFFFFFFu);

            const std::wstring wName = m_fileName.toStdWString();
            const size_t maxChars = (sizeof(fd.cFileName) / sizeof(wchar_t)) - 1;
            const size_t copyLen = qMin(wName.size(), maxChars);
            wmemcpy(fd.cFileName, wName.c_str(), copyLen);
            fd.cFileName[copyLen] = L'\0';

            GlobalUnlock(hMem);
            pmedium->tymed = TYMED_HGLOBAL;
            pmedium->hGlobal = hMem;
            pmedium->pUnkForRelease = nullptr;
            return S_OK;
        }

        if (pformatetcIn->cfFormat == m_cfFileContents && (pformatetcIn->tymed & TYMED_ISTREAM)
            && (pformatetcIn->lindex == 0 || pformatetcIn->lindex == -1)) {
            if (!m_fetchCb)
                return E_FAIL;

            const QString tempDir = QDir::cleanPath(QDir::tempPath() + QStringLiteral("/EmbStation_sftp_drag"));
            QDir().mkpath(tempDir);
            const QString uniqueTag = QUuid::createUuid().toString(QUuid::Id128).left(12);
            const QString tempPath = QDir::toNativeSeparators(
                tempDir + QLatin1Char('/') + uniqueTag + QLatin1Char('_') + QFileInfo(m_fileName).fileName());

            QString err;
            if (!m_fetchCb(tempPath, &err)) {
                m_lastError = err.isEmpty() ? QStringLiteral("Failed to download remote file") : err;
                return E_FAIL;
            }

            HANDLE hFile = CreateFileW(
                reinterpret_cast<LPCWSTR>(tempPath.utf16()),
                GENERIC_READ,
                FILE_SHARE_READ | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr);
            if (hFile == INVALID_HANDLE_VALUE) {
                m_lastError = QStringLiteral("Failed to open staged file for drop");
                return HRESULT_FROM_WIN32(GetLastError());
            }

            m_fetchedOk = true;
            pmedium->tymed = TYMED_ISTREAM;
            pmedium->pstm = new TempFileIStream(hFile, tempPath);
            pmedium->pUnkForRelease = nullptr;
            return S_OK;
        }

        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *pformatetc) override
    {
        if (!pformatetc)
            return E_POINTER;
        if (pformatetc->cfFormat == m_cfFileGroupDesc && (pformatetc->tymed & TYMED_HGLOBAL))
            return S_OK;
        if (pformatetc->cfFormat == m_cfFileContents && (pformatetc->tymed & TYMED_ISTREAM)
            && (pformatetc->lindex == 0 || pformatetc->lindex == -1))
            return S_OK;
        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *pformatetcOut) override
    {
        if (pformatetcOut)
            pformatetcOut->ptd = nullptr;
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC **ppenumFormatEtc) override
    {
        if (!ppenumFormatEtc)
            return E_POINTER;
        if (dwDirection != DATADIR_GET) {
            *ppenumFormatEtc = nullptr;
            return E_NOTIMPL;
        }
        *ppenumFormatEtc = new SimpleEnumFormatEtc(m_formats, 2);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    std::atomic<LONG> m_refCount{ 1 };
    QString m_fileName;
    qint64 m_fileSize = 0;
    NativeFileDrag::FetchFileCallback m_fetchCb;
    CLIPFORMAT m_cfFileGroupDesc = 0;
    CLIPFORMAT m_cfFileContents = 0;
    FORMATETC m_formats[2]{};
    QString m_lastError;
    bool m_fetchedOk = false;
};

class LocalHdropDataObject final : public IDataObject
{
public:
    explicit LocalHdropDataObject(const QString &localPath)
        : m_nativePath(QDir::toNativeSeparators(localPath))
    {
        m_format = FORMATETC{ CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override
    {
        if (!ppv)
            return E_POINTER;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IDataObject)) {
            *ppv = static_cast<IDataObject *>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_refCount); }

    ULONG STDMETHODCALLTYPE Release() override
    {
        const LONG c = --m_refCount;
        if (c == 0)
            delete this;
        return static_cast<ULONG>(c);
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC *pformatetcIn, STGMEDIUM *pmedium) override
    {
        if (!pformatetcIn || !pmedium)
            return E_POINTER;
        ZeroMemory(pmedium, sizeof(STGMEDIUM));
        if (pformatetcIn->cfFormat != CF_HDROP || !(pformatetcIn->tymed & TYMED_HGLOBAL))
            return DV_E_FORMATETC;

        const std::wstring wPath = m_nativePath.toStdWString();
        const SIZE_T bytes = sizeof(DROPFILES) + (wPath.size() + 2) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GHND, bytes);
        if (!hMem)
            return E_OUTOFMEMORY;

        auto *df = static_cast<DROPFILES *>(GlobalLock(hMem));
        df->pFiles = sizeof(DROPFILES);
        df->fWide = TRUE;
        wchar_t *dst = reinterpret_cast<wchar_t *>(reinterpret_cast<BYTE *>(df) + sizeof(DROPFILES));
        wmemcpy(dst, wPath.c_str(), wPath.size());
        dst[wPath.size()] = L'\0';
        dst[wPath.size() + 1] = L'\0';
        GlobalUnlock(hMem);

        pmedium->tymed = TYMED_HGLOBAL;
        pmedium->hGlobal = hMem;
        pmedium->pUnkForRelease = nullptr;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC *, STGMEDIUM *) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC *pformatetc) override
    {
        if (!pformatetc)
            return E_POINTER;
        return (pformatetc->cfFormat == CF_HDROP && (pformatetc->tymed & TYMED_HGLOBAL)) ? S_OK : DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC *, FORMATETC *pformatetcOut) override
    {
        if (pformatetcOut)
            pformatetcOut->ptd = nullptr;
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC *, STGMEDIUM *, BOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC **ppenumFormatEtc) override
    {
        if (!ppenumFormatEtc)
            return E_POINTER;
        if (dwDirection != DATADIR_GET) {
            *ppenumFormatEtc = nullptr;
            return E_NOTIMPL;
        }
        *ppenumFormatEtc = new SimpleEnumFormatEtc(&m_format, 1);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC *, DWORD, IAdviseSink *, DWORD *) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA **) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    std::atomic<LONG> m_refCount{ 1 };
    QString m_nativePath;
    FORMATETC m_format{};
};

} // namespace
#endif // Q_OS_WIN

namespace NativeFileDrag {

DragOutcome startVirtualFileDrag(const QString &fileName,
                                 qint64 fileSizeBytes,
                                 const FetchFileCallback &fetchOnDrop,
                                 QString *errorOut)
{
#ifdef Q_OS_WIN
    if (fileName.trimmed().isEmpty() || !fetchOnDrop) {
        if (errorOut)
            *errorOut = QStringLiteral("Invalid drag file parameters");
        return DragOutcome::Failed;
    }

    const HRESULT oleHr = OleInitialize(nullptr);
    const bool didInit = SUCCEEDED(oleHr);

    auto *dataObj = new VirtualFileDataObject(fileName, fileSizeBytes, fetchOnDrop);
    auto *dropSrc = new SimpleDropSource();

    DWORD effect = DROPEFFECT_NONE;
    const HRESULT hr = DoDragDrop(dataObj, dropSrc, DROPEFFECT_COPY, &effect);

    DragOutcome outcome = DragOutcome::Cancelled;
    if (dataObj->hadFetchError()) {
        if (errorOut)
            *errorOut = dataObj->lastError();
        outcome = DragOutcome::Failed;
    } else if (hr == DRAGDROP_S_DROP && (effect != DROPEFFECT_NONE || dataObj->wasDroppedAndFetched())) {
        outcome = DragOutcome::Dropped;
    }

    dropSrc->Release();
    dataObj->Release();
    if (didInit)
        OleUninitialize();

    return outcome;
#else
    Q_UNUSED(fileName)
    Q_UNUSED(fileSizeBytes)
    Q_UNUSED(fetchOnDrop)
    if (errorOut)
        *errorOut = QStringLiteral("Native drag-out is only supported on Windows");
    return DragOutcome::Failed;
#endif
}

DragOutcome startLocalPathDrag(const QString &localPath, QString *errorOut)
{
#ifdef Q_OS_WIN
    if (!QFileInfo::exists(localPath)) {
        if (errorOut)
            *errorOut = QStringLiteral("Staged path does not exist");
        return DragOutcome::Failed;
    }

    const HRESULT oleHr = OleInitialize(nullptr);
    const bool didInit = SUCCEEDED(oleHr);

    auto *dataObj = new LocalHdropDataObject(localPath);
    auto *dropSrc = new SimpleDropSource();

    DWORD effect = DROPEFFECT_NONE;
    const HRESULT hr = DoDragDrop(dataObj, dropSrc, DROPEFFECT_COPY, &effect);

    dropSrc->Release();
    dataObj->Release();
    if (didInit)
        OleUninitialize();

    return (hr == DRAGDROP_S_DROP && effect != DROPEFFECT_NONE) ? DragOutcome::Dropped : DragOutcome::Cancelled;
#else
    Q_UNUSED(localPath)
    if (errorOut)
        *errorOut = QStringLiteral("Native drag-out is only supported on Windows");
    return DragOutcome::Failed;
#endif
}

} // namespace NativeFileDrag
