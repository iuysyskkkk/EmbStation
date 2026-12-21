#ifndef NATIVEFILEDRAG_H
#define NATIVEFILEDRAG_H

#include <QString>
#include <functional>

// Native Windows OLE Drag-Out helper for dragging remote SFTP files/folders
// directly onto Windows Desktop, File Explorer, or any external desktop app.
// - Remote files use delayed virtual file transfer (CFSTR_FILEDESCRIPTORW + CFSTR_FILECONTENTS):
//   drag starts in 0 ms and downloads lazily ONLY when the user drops onto a target.
// - Remote directories stage to a temporary folder and use standard CF_HDROP.
namespace NativeFileDrag {

using FetchFileCallback = std::function<bool(const QString &destTempPath, QString *errorOut)>;

enum class DragOutcome {
    Dropped,
    Cancelled,
    Failed
};

// Starts a native OS drag-out operation for a single remote file (lazy download on drop).
DragOutcome startVirtualFileDrag(const QString &fileName,
                                 qint64 fileSizeBytes,
                                 const FetchFileCallback &fetchOnDrop,
                                 QString *errorOut = nullptr);

// Starts a native OS drag-out operation for an already-staged local file or folder path (CF_HDROP).
DragOutcome startLocalPathDrag(const QString &localPath,
                               QString *errorOut = nullptr);

} // namespace NativeFileDrag

#endif // NATIVEFILEDRAG_H
