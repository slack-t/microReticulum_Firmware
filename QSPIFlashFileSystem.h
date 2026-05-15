/*
 * QSPIFlashFileSystem.h — microStore adapter for the XIAO nRF52840 onboard
 * P25Q16H 2 MB QSPI flash.
 *
 * Wires Adafruit_SPIFlash 4.x (QSPI transport) into the BSP's generic
 * Adafruit_LittleFS class via a custom lfs_config, giving us the same
 * File API as InternalFSFileSystem without touching internal flash or
 * using the deprecated FlashFileSystem.h from SPIFlash 3.x.
 *
 * Build flag:  -DUSTORE_USE_QSPIFLASHFS
 * Lib dep:     adafruit/Adafruit SPIFlash@^4.0.0
 */

#pragma once

#if defined(USTORE_USE_QSPIFLASHFS)

#include <microStore/File.h>
#include <microStore/FileSystem.h>

#include <Adafruit_SPIFlash.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>   // pulls in Adafruit_LittleFS_Namespace::File

using namespace Adafruit_LittleFS_Namespace;

// ── Static flash objects ─────────────────────────────────────────────────────
// Adafruit_FlashTransport_QSPI reads PIN_QSPI_* from variant.h automatically.
// Adafruit_SPIFlash::begin() detects P25Q16H via JEDEC ID using
// EXTERNAL_FLASH_DEVICES defined in Seeed XIAO nRF52840 variant.h.

static Adafruit_FlashTransport_QSPI _qspi_transport;
static Adafruit_SPIFlash            _qspi_flash(&_qspi_transport);

// ── LittleFS callbacks ───────────────────────────────────────────────────────
// block_size = SFLASH_SECTOR_SIZE (4096 bytes), so block == sector number.

static int _qspi_lfs_read(const struct lfs_config* c, lfs_block_t block,
                          lfs_off_t off, void* buf, lfs_size_t size) {
    (void)c;
    return (_qspi_flash.readBuffer(block * SFLASH_SECTOR_SIZE + off,
                                   (uint8_t*)buf, size) == size)
           ? LFS_ERR_OK : LFS_ERR_IO;
}

static int _qspi_lfs_prog(const struct lfs_config* c, lfs_block_t block,
                          lfs_off_t off, const void* buf, lfs_size_t size) {
    (void)c;
    return (_qspi_flash.writeBuffer(block * SFLASH_SECTOR_SIZE + off,
                                    (uint8_t const*)buf, size) == size)
           ? LFS_ERR_OK : LFS_ERR_IO;
}

static int _qspi_lfs_erase(const struct lfs_config* c, lfs_block_t block) {
    (void)c;
    return _qspi_flash.eraseSector(block) ? LFS_ERR_OK : LFS_ERR_IO;
}

static int _qspi_lfs_sync(const struct lfs_config* c) {
    (void)c;
    return LFS_ERR_OK; // NOR flash writes are immediate
}

// ── lfs_config + LittleFS instance ──────────────────────────────────────────
// P25Q16H: 2 MB, 4096-byte sectors, 256-byte pages.

static struct lfs_config _qspi_lfs_cfg = {
    .context        = nullptr,
    .read           = _qspi_lfs_read,
    .prog           = _qspi_lfs_prog,
    .erase          = _qspi_lfs_erase,
    .sync           = _qspi_lfs_sync,
    .read_size      = 4,
    .prog_size      = 256,
    .block_size  = SFLASH_SECTOR_SIZE,  // 4096
    .block_count = 0,   // filled in at init() once flash size is known
    .lookahead   = 128, // v1 field name; must be a multiple of 32
};

static Adafruit_LittleFS QSPIFlashFS(&_qspi_lfs_cfg);

// ─────────────────────────────────────────────────────────────────────────────

namespace microStore { namespace Adapters {

class QSPIFlashFileSystem : public microStore::FileSystem {

public:
    QSPIFlashFileSystem() : microStore::FileSystem(new FileSystemImpl()) {}
    virtual ~QSPIFlashFileSystem() {}

    void* operator new(std::size_t) = delete;
    void* operator new[](std::size_t) = delete;
    void* operator new(std::size_t, void*) = delete;

protected:

    class FileImpl : public microStore::FileImpl {
    private:
        std::unique_ptr<Adafruit_LittleFS_Namespace::File> _file;
        bool _closed = false;

    public:
        FileImpl(Adafruit_LittleFS_Namespace::File* file)
            : microStore::FileImpl(), _file(file) {}
        virtual ~FileImpl() { if (!_closed) close(); }

        inline virtual const char* name()  const { return _file->name(); }
        inline virtual size_t      size()  const { return _file->size(); }
        inline virtual void        close()       { _file->close(); _closed = true; }

        inline virtual int    read()                              { return _file->read(); }
        inline virtual size_t write(uint8_t ch)                   { return _file->write(ch); }
        inline virtual size_t read (uint8_t* buf, size_t n)       { return _file->read(buf, n); }
        inline virtual size_t write(const uint8_t* buf, size_t n) { return _file->write(buf, n); }

        inline virtual int    available() { return _file->available(); }
        inline virtual int    peek()      { return _file->peek(); }
        inline virtual size_t tell()      { return _file->position(); }

        // Adafruit_LittleFS File only supports absolute seek (SEEK_SET).
        // Emulate SEEK_CUR and SEEK_END — identical to InternalFSFileSystem.
        inline virtual long seek(uint32_t pos, microStore::SeekMode mode) {
            uint32_t target;
            switch (mode) {
                case microStore::SeekMode::SeekModeCur:
                    target = _file->position() + pos; break;
                case microStore::SeekMode::SeekModeEnd:
                    target = _file->size() + pos;     break;
                default:
                    target = pos;                     break;
            }
            return _file->seek(target) ? (long)target : -1L;
        }

        inline virtual void flush()           { _file->flush(); }
        inline virtual bool isValid() const   { return _file && !_closed; }
    };

    class FileSystemImpl : public microStore::FileSystemImpl {
    public:
        FileSystemImpl() {}
        virtual ~FileSystemImpl() {}

    private:
        bool _initialized = false;

        static int _countBlock(void* p, lfs_block_t) { *(uint32_t*)p += 1; return 0; }
        static uint32_t _totalBytes()  { return _qspi_lfs_cfg.block_count * _qspi_lfs_cfg.block_size; }
        static uint32_t _usedBytes()   {
            uint32_t n = 0;
            lfs_traverse(QSPIFlashFS._getFS(), _countBlock, &n);
            return n * _qspi_lfs_cfg.block_size;
        }

        virtual bool format() override {
            if (!_initialized) return false;
            return QSPIFlashFS.format();
        }

        virtual bool init() override {
            printf("[ustore] Initializing QSPIFlashFileSystem\n");

            // nRF52840 SPIM3 and QSPI share the HF clock domain. The SX126x
            // radio driver uses NRF_SPIM3; disable it around begin() to prevent
            // bus contention during QSPI ACTIVATE.
            uint32_t spim3_enable_saved = NRF_SPIM3->ENABLE;
            NRF_SPIM3->ENABLE = 0;

            // nrfx_qspi_init() returns NRFX_ERROR_INVALID_STATE if its internal
            // state machine is not UNINITIALIZED (e.g. the DFU bootloader left
            // it initialized). Direct register writes (ENABLE=0) bypass that
            // state machine, so nrfx_qspi_init would still fail. Call
            // _qspi_transport.end() (→ nrfx_qspi_uninit()) to properly reset
            // m_cb.state. NRFX_ASSERT is a no-op in this BSP build, so the call
            // is safe regardless of the current driver state.
            _qspi_transport.end();

            bool flash_ok = _qspi_flash.begin();

            // Restore SPIM3 so the radio can resume SPI transactions.
            NRF_SPIM3->ENABLE = spim3_enable_saved;

            if (!flash_ok) {
                printf("[ustore] QSPI flash begin() failed!\n");
                return false;
            }

            printf("[ustore] QSPI flash JEDEC ID: 0x%08lX  size: %lu KB\n",
                   (unsigned long)_qspi_flash.getJEDECID(),
                   (unsigned long)(_qspi_flash.size() / 1024));

            // Fill in block_count now that flash size is known
            _qspi_lfs_cfg.block_count = _qspi_flash.size() / SFLASH_SECTOR_SIZE;

            if (!QSPIFlashFS.begin(&_qspi_lfs_cfg)) {
                printf("[ustore] LittleFS mount failed — formatting\n");
                if (!QSPIFlashFS.format() || !QSPIFlashFS.begin(&_qspi_lfs_cfg)) {
                    printf("[ustore] Format/remount failed!\n");
                    return false;
                }
            }

            _initialized = true;
            printf("[ustore] QSPI LittleFS mounted: %lu KB total\n",
                   (unsigned long)(_totalBytes() / 1024));
            return true;
        }

        virtual microStore::File open(const char* path, microStore::File::Mode mode,
                                      const bool create = false) override {
            if (!_initialized) return {};
            int pmode;
            switch (mode) {
                case microStore::File::ModeRead:
                    pmode = FILE_O_READ; break;
                case microStore::File::ModeWrite:
                    pmode = FILE_O_WRITE;
                    if (QSPIFlashFS.exists(path)) QSPIFlashFS.remove(path);
                    break;
                case microStore::File::ModeAppend:
                    pmode = FILE_O_WRITE; break;
                case microStore::File::ModeReadWrite:
                    pmode = FILE_O_READ | FILE_O_WRITE;
                    if (QSPIFlashFS.exists(path)) QSPIFlashFS.remove(path);
                    break;
                case microStore::File::ModeReadAppend:
                    pmode = FILE_O_READ | FILE_O_WRITE; break;
                default:
                    return {};
            }
            Adafruit_LittleFS_Namespace::File* file =
                new Adafruit_LittleFS_Namespace::File(QSPIFlashFS);
            if (!file->open(path, pmode)) {
                delete file;
                return {};
            }
            return microStore::File(new FileImpl(file));
        }

        virtual bool exists(const char* path)  override { if (!_initialized) return false; return QSPIFlashFS.exists(path); }
        virtual bool remove(const char* path)  override { if (!_initialized) return false; return QSPIFlashFS.remove(path); }
        virtual bool rename(const char* f, const char* t) override { if (!_initialized) return false; return QSPIFlashFS.rename(f, t); }
        virtual bool mkdir(const char* path)   override { if (!_initialized) return false; return QSPIFlashFS.mkdir(path); }
        virtual bool rmdir(const char* path)   override { if (!_initialized) return false; return QSPIFlashFS.rmdir_r(path); }

        virtual bool isDirectory(const char* path) override { if (!_initialized) return false;
            Adafruit_LittleFS_Namespace::File file(QSPIFlashFS);
            if (file.open(path, FILE_O_READ)) {
                bool is_dir = file.isDirectory();
                file.close();
                return is_dir;
            }
            return false;
        }

        virtual std::list<std::string> listDirectory(const char* path,
                                                     Callbacks::DirectoryListing callback = nullptr) override {
            std::list<std::string> files;
            if (!_initialized) return files;
            Adafruit_LittleFS_Namespace::File root = QSPIFlashFS.open(path);
            if (!root) return files;
            Adafruit_LittleFS_Namespace::File file = root.openNextFile();
            while (file) {
                if (!file.isDirectory()) {
                    char* name = (char*)file.name();
                    if (callback) callback(name);
                    else files.push_back(name);
                }
                file.close();
                file = root.openNextFile();
            }
            root.close();
            return files;
        }

        virtual size_t storageSize()      override { if (!_initialized) return 0; return _totalBytes(); }
        virtual size_t storageAvailable() override {
            if (!_initialized) return 0;
            uint32_t total = _totalBytes();
            uint32_t used  = _usedBytes();
            return (total > used) ? (total - used) : 0;
        }
    };
};

} }

#endif // USTORE_USE_QSPIFLASHFS
