#include "VirtualClipboard.h"
#include <ole2.h>
#include <shlobj.h>
#include <algorithm>
#include <cstring>

namespace {

constexpr UINT WM_VC_SET_FILES = WM_APP + 1;
constexpr UINT WM_VC_CLEAR     = WM_APP + 2;

class RemoteFileStream : public IStream {
public:
    RemoteFileStream(uint32_t transferId, uint32_t fileId, uint64_t size,
                     VirtualClipboard::PullFn pullFn, VirtualClipboard::CancelFn cancelFn)
        : m_ref(1), m_transferId(transferId), m_fileId(fileId), m_size(size),
          m_pullFn(std::move(pullFn)), m_cancelFn(std::move(cancelFn)) {}

    ~RemoteFileStream() {
        if (m_started && !m_completed && m_cancelFn) {
            m_cancelFn(m_transferId);
        }
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_ISequentialStream || riid == IID_IStream) {
            *ppv = static_cast<IStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(--m_ref);
        if (r == 0) delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE Read(void* pv, ULONG cb, ULONG* pcbRead) override {
        if (pcbRead) *pcbRead = 0;
        if (!pv) return E_POINTER;
        if (cb == 0 || m_pos >= m_size) {
            m_completed = true;
            return S_FALSE;
        }
        m_started = true;
        DWORD want = static_cast<DWORD>((std::min)(static_cast<uint64_t>(cb), m_size - m_pos));
        DWORD got = 0;
        bool eof = false;
        if (!m_pullFn || !m_pullFn(m_transferId, m_fileId, m_pos, static_cast<BYTE*>(pv), want, got, eof)) {
            return E_FAIL;
        }
        m_pos += got;
        if (m_pos >= m_size || eof) m_completed = true;
        if (pcbRead) *pcbRead = got;
        return (got > 0) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Write(const void*, ULONG, ULONG*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER dlibMove, DWORD dwOrigin, ULARGE_INTEGER* plibNewPosition) override {
        int64_t next = static_cast<int64_t>(m_pos);
        if (dwOrigin == STREAM_SEEK_SET) next = dlibMove.QuadPart;
        else if (dwOrigin == STREAM_SEEK_CUR) next += dlibMove.QuadPart;
        else if (dwOrigin == STREAM_SEEK_END) next = static_cast<int64_t>(m_size) + dlibMove.QuadPart;
        else return STG_E_INVALIDFUNCTION;

        if (next < 0) return STG_E_INVALIDFUNCTION;
        m_pos = static_cast<uint64_t>(next);
        if (plibNewPosition) plibNewPosition->QuadPart = m_pos;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream*, ULARGE_INTEGER, ULARGE_INTEGER*, ULARGE_INTEGER*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Revert() override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER, ULARGE_INTEGER, DWORD) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE Stat(STATSTG* pstatstg, DWORD) override {
        if (!pstatstg) return E_POINTER;
        memset(pstatstg, 0, sizeof(*pstatstg));
        pstatstg->type = STGTY_STREAM;
        pstatstg->cbSize.QuadPart = m_size;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IStream**) override { return E_NOTIMPL; }

private:
    std::atomic<LONG> m_ref;
    uint32_t m_transferId;
    uint32_t m_fileId;
    uint64_t m_size;
    uint64_t m_pos = 0;
    bool m_started = false;
    bool m_completed = false;
    VirtualClipboard::PullFn m_pullFn;
    VirtualClipboard::CancelFn m_cancelFn;
};

class RemoteEnumFormatEtc : public IEnumFORMATETC {
public:
    RemoteEnumFormatEtc(const std::vector<FORMATETC>& fmts, size_t idx = 0)
        : m_ref(1), m_fmts(fmts), m_idx(idx) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumFORMATETC) {
            *ppv = static_cast<IEnumFORMATETC*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(--m_ref);
        if (r == 0) delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE Next(ULONG celt, FORMATETC* rgelt, ULONG* pceltFetched) override {
        if (!rgelt) return E_POINTER;
        ULONG fetched = 0;
        while (fetched < celt && m_idx < m_fmts.size()) {
            rgelt[fetched++] = m_fmts[m_idx++];
        }
        if (pceltFetched) *pceltFetched = fetched;
        return (fetched == celt) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Skip(ULONG celt) override {
        m_idx = (std::min)(m_idx + celt, m_fmts.size());
        return (m_idx < m_fmts.size()) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE Reset() override {
        m_idx = 0;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Clone(IEnumFORMATETC** ppenum) override {
        if (!ppenum) return E_POINTER;
        *ppenum = new RemoteEnumFormatEtc(m_fmts, m_idx);
        return S_OK;
    }

private:
    std::atomic<LONG> m_ref;
    std::vector<FORMATETC> m_fmts;
    size_t m_idx;
};

class RemoteDataObject : public IDataObject {
public:
    RemoteDataObject(uint32_t transferId, std::vector<RemoteFileEntry> entries,
                     VirtualClipboard::PullFn pullFn, VirtualClipboard::CancelFn cancelFn)
        : m_ref(1), m_transferId(transferId), m_entries(std::move(entries)),
          m_pullFn(std::move(pullFn)), m_cancelFn(std::move(cancelFn)) {
        m_cfDesc = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW));
        m_cfContents = static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_FILECONTENTS));
        m_fmts.push_back(FORMATETC{ m_cfDesc, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL });
        m_fmts.push_back(FORMATETC{ m_cfContents, nullptr, DVASPECT_CONTENT, -1, TYMED_ISTREAM });
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IDataObject) {
            *ppv = static_cast<IDataObject*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(++m_ref); }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = static_cast<ULONG>(--m_ref);
        if (r == 0) delete this;
        return r;
    }

    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* pfe, STGMEDIUM* pmed) override {
        if (!pfe || !pmed) return E_POINTER;
        memset(pmed, 0, sizeof(*pmed));

        if (pfe->cfFormat == m_cfDesc && (pfe->tymed & TYMED_HGLOBAL)) {
            size_t count = m_entries.size();
            size_t bytes = sizeof(UINT) + count * sizeof(FILEDESCRIPTORW);
            HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, bytes);
            if (!hMem) return E_OUTOFMEMORY;

            auto* fgd = static_cast<FILEGROUPDESCRIPTORW*>(GlobalLock(hMem));
            if (!fgd) {
                GlobalFree(hMem);
                return E_OUTOFMEMORY;
            }
            fgd->cItems = static_cast<UINT>(count);
            for (size_t i = 0; i < count; ++i) {
                const auto& e = m_entries[i];
                FILEDESCRIPTORW& d = fgd->fgd[i];
                d.dwFlags = FD_ATTRIBUTES | FD_FILESIZE | FD_PROGRESSUI;
                d.dwFileAttributes = e.isDir ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
                d.nFileSizeHigh = static_cast<DWORD>(e.size >> 32);
                d.nFileSizeLow = static_cast<DWORD>(e.size & 0xFFFFFFFFULL);
                wcsncpy_s(d.cFileName, MAX_PATH, e.relPath.c_str(), _TRUNCATE);
            }
            GlobalUnlock(hMem);
            pmed->tymed = TYMED_HGLOBAL;
            pmed->hGlobal = hMem;
            pmed->pUnkForRelease = nullptr;
            return S_OK;
        }

        if (pfe->cfFormat == m_cfContents && (pfe->tymed & TYMED_ISTREAM)) {
            if (pfe->lindex < 0 || static_cast<size_t>(pfe->lindex) >= m_entries.size()) {
                return DV_E_LINDEX;
            }
            const auto& e = m_entries[pfe->lindex];
            if (e.isDir) return E_FAIL;
            pmed->tymed = TYMED_ISTREAM;
            pmed->pstm = new RemoteFileStream(m_transferId, e.fileId, e.size, m_pullFn, m_cancelFn);
            pmed->pUnkForRelease = nullptr;
            return S_OK;
        }

        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* pfe) override {
        if (!pfe) return E_POINTER;
        if (pfe->cfFormat == m_cfDesc && (pfe->tymed & TYMED_HGLOBAL)) return S_OK;
        if (pfe->cfFormat == m_cfContents && (pfe->tymed & TYMED_ISTREAM)) return S_OK;
        return DV_E_FORMATETC;
    }

    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*, FORMATETC* pOut) override {
        if (pOut) pOut->ptd = nullptr;
        return DATA_S_SAMEFORMATETC;
    }

    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }

    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD dwDirection, IEnumFORMATETC** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        if (dwDirection == DATADIR_GET) {
            *ppEnum = new RemoteEnumFormatEtc(m_fmts);
            return S_OK;
        }
        *ppEnum = nullptr;
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }

private:
    std::atomic<LONG> m_ref;
    uint32_t m_transferId;
    std::vector<RemoteFileEntry> m_entries;
    VirtualClipboard::PullFn m_pullFn;
    VirtualClipboard::CancelFn m_cancelFn;
    CLIPFORMAT m_cfDesc = 0;
    CLIPFORMAT m_cfContents = 0;
    std::vector<FORMATETC> m_fmts;
};

} // namespace

VirtualClipboard::~VirtualClipboard() {
    Stop();
}

void VirtualClipboard::Start(std::function<void(DWORD)> onClipSeqChanged) {
    if (m_running.exchange(true)) return;
    m_onClipSeqChanged = std::move(onClipSeqChanged);
    m_thread = std::thread(&VirtualClipboard::StaLoop, this);
}

void VirtualClipboard::Stop() {
    if (!m_running.exchange(false)) return;
    DWORD tid = m_staThreadId.load();
    if (tid != 0) PostThreadMessageW(tid, WM_QUIT, 0, 0);
    if (m_thread.joinable()) m_thread.join();
    m_staThreadId.store(0);
}

void VirtualClipboard::SetRemoteFiles(uint32_t transferId, std::vector<RemoteFileEntry> entries,
                                      PullFn pullFn, CancelFn cancelFn) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_pending = PendingOffer{ transferId, std::move(entries), std::move(pullFn), std::move(cancelFn) };
        m_hasPending = true;
    }
    DWORD tid = m_staThreadId.load();
    if (tid != 0) PostThreadMessageW(tid, WM_VC_SET_FILES, 0, 0);
}

void VirtualClipboard::ClearIfOwned() {
    DWORD tid = m_staThreadId.load();
    if (tid != 0) PostThreadMessageW(tid, WM_VC_CLEAR, 0, 0);
}

void VirtualClipboard::StaLoop() {
    OleInitialize(nullptr);
    MSG msg{};
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    m_staThreadId.store(GetCurrentThreadId());

    IDataObject* currentObj = nullptr;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_VC_SET_FILES) {
            PendingOffer offer;
            bool has = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_hasPending) {
                    offer = std::move(m_pending);
                    m_hasPending = false;
                    has = true;
                }
            }
            if (has && !offer.entries.empty()) {
                if (currentObj) {
                    currentObj->Release();
                    currentObj = nullptr;
                }
                currentObj = new RemoteDataObject(offer.transferId, std::move(offer.entries),
                    std::move(offer.pullFn), std::move(offer.cancelFn));
                if (SUCCEEDED(OleSetClipboard(currentObj))) {
                    if (m_onClipSeqChanged) {
                        m_onClipSeqChanged(GetClipboardSequenceNumber());
                    }
                }
            }
            continue;
        }
        if (msg.message == WM_VC_CLEAR) {
            if (currentObj) {
                if (OleIsCurrentClipboard(currentObj) == S_OK) {
                    OleSetClipboard(nullptr);
                }
                currentObj->Release();
                currentObj = nullptr;
            }
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (currentObj) {
        if (OleIsCurrentClipboard(currentObj) == S_OK) {
            OleSetClipboard(nullptr);
        }
        currentObj->Release();
        currentObj = nullptr;
    }
    OleUninitialize();
}
