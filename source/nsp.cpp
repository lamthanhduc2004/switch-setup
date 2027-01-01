// Quy trình cài theo Sphaira (sphaira/source/yati/yati.cpp, GPL-3.0), rút gọn cho NSP không có ticket.
#include "nsp.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <strings.h>
#include <vector>
#include "sphaira_types.hpp"

using namespace sphaira;

namespace {

#define TRY(expr) do { if (const Result rc_ = (expr); R_FAILED(rc_)) return rc_; } while (0)

constexpr Result BadNsp = MAKERESULT(Module_Libnx, LibnxError_BadInput);
constexpr Result ReadError = MAKERESULT(Module_Libnx, LibnxError_IoError);
constexpr size_t ChunkSize = 0x100000;
constexpr NcmStorageId Storages[] = {NcmStorageId_SdCard, NcmStorageId_BuiltInUser};

struct Entry {
    std::string name;
    u64 offset, size;
};

struct Content {
    NcmContentId id;
    NcmPlaceHolderId placeholder;
};

using Progress = void (*)(const char *, int);

bool parsePfs0(FILE *f, std::vector<Entry> &out) {
    struct { u32 magic, count, strings, reserved; } h;
    struct Raw { u64 offset, size; u32 name, reserved; };
    if (fseeko(f, 0, SEEK_END) != 0) return false;
    const u64 total = ftello(f);
    if (fseeko(f, 0, SEEK_SET) != 0 || fread(&h, sizeof(h), 1, f) != 1) return false;
    if (h.magic != 0x30534650 || !h.count || h.count > 64 || !h.strings || h.strings > 0x10000) return false;
    std::vector<Raw> raw(h.count);
    std::vector<char> names(h.strings);
    if (fread(raw.data(), sizeof(Raw), h.count, f) != h.count || fread(names.data(), 1, h.strings, f) != h.strings) return false;
    names.back() = 0;
    const u64 base = sizeof(h) + sizeof(Raw) * h.count + h.strings;
    if (base > total) return false;
    for (const Raw &r : raw) {
        const u64 room = total - base;
        if (r.name >= h.strings || r.offset > room || r.size > room - r.offset) return false; // File chép thiếu
        out.push_back({names.data() + r.name, base + r.offset, r.size});
    }
    return true;
}

std::string hex(const NcmContentId &id) {
    std::string s;
    char b[3];
    for (const u8 c : id.c) {
        snprintf(b, sizeof(b), "%02x", c);
        s += b;
    }
    return s;
}

bool parseId(const std::string &name, NcmContentId &id) {
    if (name.size() < 32) return false;
    for (int i = 0; i < 16; i++) {
        char *end;
        const char b[3] = {name[i * 2], name[i * 2 + 1], 0};
        id.c[i] = strtoul(b, &end, 16);
        if (end != b + 2) return false;
    }
    return true;
}

// Ghi một NCA vào vùng tạm, rồi so SHA-256. wanted == nullptr: so với tên file (16 byte đầu của hash).
Result writeContent(NcmContentStorage *cs, FILE *f, const Entry &e, const u8 *wanted, std::vector<Content> &written,
                    u64 &done, u64 total, Progress progress) {
    Content c;
    if (!parseId(e.name, c.id)) return BadNsp;
    TRY(ncmContentStorageGeneratePlaceHolderId(cs, &c.placeholder));
    TRY(ncmContentStorageCreatePlaceHolder(cs, &c.id, &c.placeholder, e.size));
    written.push_back(c); // Từ đây, nếu lỗi thì nơi gọi dọn vùng tạm
    if (fseeko(f, e.offset, SEEK_SET) != 0) return ReadError;
    std::vector<u8> buf(ChunkSize);
    Sha256Context sha;
    sha256ContextCreate(&sha);
    for (u64 off = 0; off < e.size;) {
        const size_t n = e.size - off < buf.size() ? e.size - off : buf.size();
        if (fread(buf.data(), 1, n, f) != n) return ReadError;
        sha256ContextUpdate(&sha, buf.data(), n);
        TRY(ncmContentStorageWritePlaceHolder(cs, &c.placeholder, off, buf.data(), n));
        off += n;
        done += n;
        progress("Dang cai NSP", done * 100 / total);
    }
    u8 hash[SHA256_HASH_SIZE];
    sha256ContextGetHash(&sha, hash);
    return memcmp(hash, wanted ? wanted : c.id.c, wanted ? sizeof(hash) : sizeof(c.id)) == 0 ? 0 : BadNsp;
}

Result readCnmt(NcmContentStorage *cs, const NcmPlaceHolderId &ph, u64 tid, CnmtHeader &header,
                NcmApplicationMetaExtendedHeader &extended, std::vector<NcmPackagedContentInfo> &infos) {
    char path[FS_MAX_PATH] = {};
    TRY(ncmContentStorageFlushPlaceHolder(cs));
    TRY(ncmContentStorageGetPlaceHolderPath(cs, path, sizeof(path), &ph));
    FsFileSystem fs;
    TRY(fsOpenFileSystemWithId(&fs, tid, FsFileSystemType_ContentMeta, path, FsContentAttributes_All));
    FsDir dir;
    FsDirectoryEntry entry = {};
    s64 count = 0;
    Result rc = fsFsOpenDirectory(&fs, "/", FsDirOpenMode_ReadFiles, &dir);
    if (R_SUCCEEDED(rc)) {
        rc = fsDirRead(&dir, &count, 1, &entry);
        fsDirClose(&dir);
    }
    if (R_SUCCEEDED(rc) && count != 1) rc = BadNsp;
    FsFile file;
    if (R_SUCCEEDED(rc)) {
        char name[FS_MAX_PATH] = "/";
        memcpy(name + 1, entry.name, sizeof(name) - 2);
        rc = fsFsOpenFile(&fs, name, FsOpenMode_Read, &file);
    }
    if (R_SUCCEEDED(rc)) {
        s64 off = 0;
        const auto read = [&](void *out, u64 size) {
            u64 got = 0;
            if (R_SUCCEEDED(rc)) rc = fsFileRead(&file, off, out, size, FsReadOption_None, &got);
            if (R_SUCCEEDED(rc) && got != size) rc = BadNsp;
            off += size;
        };
        read(&header, sizeof(header));
        if (R_SUCCEEDED(rc) && (header.title_id != tid || header.meta_type != NcmContentMetaType_Application ||
                                header.meta_header.extended_header_size != sizeof(extended) ||
                                !header.meta_header.content_count || header.meta_header.content_count > 32))
            rc = BadNsp;
        if (R_SUCCEEDED(rc)) {
            read(&extended, sizeof(extended));
            infos.resize(header.meta_header.content_count);
            read(infos.data(), infos.size() * sizeof(infos[0]));
        }
        fsFileClose(&file);
    }
    fsFsClose(&fs);
    return rc;
}

Result listInstalled(NcmContentMetaDatabase *db, u64 tid, std::vector<NcmContentMetaKey> &out) {
    NcmContentMetaKey keys[16];
    s32 total = 0, n = 0;
    TRY(ncmContentMetaDatabaseList(db, &total, &n, keys, 16, NcmContentMetaType_Application, tid, tid, tid, NcmContentInstallType_Full));
    out.assign(keys, keys + n);
    return 0;
}

// Gói tự làm thường để version = 0 ở mọi bản, nên cùng version thì so thêm ID của cnmt (hash nội dung).
bool isUpToDate(u64 tid, u32 version, const NcmContentId &meta) {
    bool result = false;
    for (const NcmStorageId s : Storages) {
        NcmContentMetaDatabase db;
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, s))) continue;
        std::vector<NcmContentMetaKey> keys;
        if (R_SUCCEEDED(listInstalled(&db, tid, keys)))
            for (const auto &k : keys) {
                NcmContentId id;
                if (k.version > version) result = true;
                else if (k.version == version && R_SUCCEEDED(ncmContentMetaDatabaseGetContentIdByType(&db, &id, &k, NcmContentType_Meta)))
                    result |= memcmp(&id, &meta, sizeof(id)) == 0;
            }
        ncmContentMetaDatabaseClose(&db);
    }
    return result;
}

Result removeInstalled(u64 tid) {
    for (const NcmStorageId s : Storages) {
        NcmContentMetaDatabase db;
        NcmContentStorage cs;
        if (R_FAILED(ncmOpenContentMetaDatabase(&db, s))) continue;
        if (R_FAILED(ncmOpenContentStorage(&cs, s))) {
            ncmContentMetaDatabaseClose(&db);
            continue;
        }
        std::vector<NcmContentMetaKey> keys;
        Result rc = listInstalled(&db, tid, keys);
        for (const auto &k : keys) {
            NcmContentInfo infos[32];
            s32 n = 0;
            if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseListContentInfo(&db, &n, infos, 32, &k, 0);
            if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseRemove(&db, &k);
            if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseCommit(&db);
            for (s32 i = 0; i < n && R_SUCCEEDED(rc); i++) ncmContentStorageDelete(&cs, &infos[i].content_id);
        }
        ncmContentStorageClose(&cs);
        ncmContentMetaDatabaseClose(&db);
        TRY(rc);
    }
    return 0;
}

Result pushRecord(const NcmContentMetaKey &key) {
    TRY(nsInitialize());
    Service srv;
    Result rc = nsGetApplicationManagerInterface(&srv);
    if (R_SUCCEEDED(rc)) {
        ncm::ContentStorageRecord record = {};
        record.key = key;
        record.storage_id = NcmStorageId_SdCard;
        const struct {
            u8 last_modified_event;
            u8 padding[7];
            u64 tid;
        } in = {0x3, {0}, key.id}; // ApplicationRecordType_Installed
        rc = serviceDispatchIn(&srv, 16, in,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{&record, sizeof(record)}});
        if (R_SUCCEEDED(rc)) serviceDispatchIn(&srv, 404, key.id); // InvalidateApplicationControlCache
        serviceClose(&srv);
    }
    nsExit();
    return rc;
}

Result install(NcmContentStorage *cs, FILE *f, const std::vector<Entry> &entries, const Entry &metaEntry, u64 tid,
               std::vector<Content> &written, bool &upToDate, Progress progress) {
    u64 done = 0, total = 0;
    for (const auto &e : entries) total += e.size;
    TRY(writeContent(cs, f, metaEntry, nullptr, written, done, total, progress));

    CnmtHeader header;
    NcmApplicationMetaExtendedHeader extended;
    std::vector<NcmPackagedContentInfo> infos;
    TRY(readCnmt(cs, written[0].placeholder, tid, header, extended, infos));
    if (isUpToDate(tid, header.title_version, written[0].id)) {
        upToDate = true;
        return 0;
    }

    std::vector<NcmContentInfo> contents(1);
    contents[0].content_id = written[0].id;
    contents[0].content_type = NcmContentType_Meta;
    ncmU64ToContentInfoSize(metaEntry.size, &contents[0]);
    for (const auto &info : infos) {
        if (info.info.content_type == NcmContentType_DeltaFragment) continue;
        const std::string name = hex(info.info.content_id) + ".nca";
        const Entry *entry = nullptr;
        for (const auto &e : entries)
            if (strcasecmp(e.name.c_str(), name.c_str()) == 0) entry = &e;
        u64 size;
        ncmContentInfoSizeToU64(&info.info, &size);
        if (!entry || entry->size != size) return BadNsp;
        TRY(writeContent(cs, f, *entry, info.hash, written, done, total, progress));
        contents.push_back(info.info);
    }

    // Bản mới đã đủ và đúng: giờ mới thay bản cũ.
    TRY(removeInstalled(tid));
    while (!written.empty()) {
        const Content c = written.back();
        ncmContentStorageDelete(cs, &c.id);
        TRY(ncmContentStorageRegister(cs, &c.id, &c.placeholder));
        written.pop_back();
    }

    NcmContentMetaHeader meta = header.meta_header;
    meta.content_count = contents.size();
    meta.storage_id = 0;
    extended.required_system_version = 0;
    std::vector<u8> data(sizeof(meta) + sizeof(extended) + contents.size() * sizeof(contents[0]));
    memcpy(data.data(), &meta, sizeof(meta));
    memcpy(data.data() + sizeof(meta), &extended, sizeof(extended));
    memcpy(data.data() + sizeof(meta) + sizeof(extended), contents.data(), contents.size() * sizeof(contents[0]));
    NcmContentMetaKey key = {};
    key.id = tid;
    key.version = header.title_version;
    key.type = NcmContentMetaType_Application;
    key.install_type = NcmContentInstallType_Full;

    NcmContentMetaDatabase db;
    TRY(ncmOpenContentMetaDatabase(&db, NcmStorageId_SdCard));
    Result rc = ncmContentMetaDatabaseSet(&db, &key, data.data(), data.size());
    if (R_SUCCEEDED(rc)) rc = ncmContentMetaDatabaseCommit(&db);
    ncmContentMetaDatabaseClose(&db);
    TRY(rc);
    return pushRecord(key);
}

// Số trong "[v11]"; -1 nếu tên không có.
long fileVersion(const std::string &name) {
    const size_t p = name.rfind("[v");
    return p == std::string::npos ? -1 : atol(name.c_str() + p + 2);
}

} // namespace

std::string nspFind(u64 tid) {
    char tag[24];
    snprintf(tag, sizeof(tag), "[%016lx]", tid);
    std::string best;
    DIR *d = opendir("sdmc:/");
    if (!d) return best;
    while (const dirent *e = readdir(d)) {
        const std::string name = e->d_name;
        if (name[0] == '.' || name.size() < 4 || strcasecmp(name.c_str() + name.size() - 4, ".nsp") != 0) continue;
        bool match = false;
        for (size_t i = 0; i < name.size() && !match; i++) match = strncasecmp(name.c_str() + i, tag, strlen(tag)) == 0;
        if (match && (best.empty() || fileVersion(name) > fileVersion(best))) best = name;
    }
    closedir(d);
    return best.empty() ? best : "sdmc:/" + best;
}

NspStatus nspInstall(const std::string &path, u64 tid, std::string &message, Progress progress) {
    char s[80];
    const auto fail = [&](const char *why) { return message = why, NspStatus::Failed; };
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return fail("khong mo duoc file NSP");
    std::vector<Entry> entries;
    const Entry *meta = nullptr;
    const bool ok = parsePfs0(f, entries);
    for (const auto &e : entries)
        if (e.name.size() == 41 && strcasecmp(e.name.c_str() + 32, ".cnmt.nca") == 0) meta = &e;
    if (!ok || !meta) return fclose(f), fail("file NSP hong hoac chep thieu");

    Result rc = ncmInitialize();
    if (R_FAILED(rc)) return fclose(f), fail("khong mo duoc dich vu cai dat");
    const long version = fileVersion(path);
    NspStatus status = NspStatus::Failed;
        NcmContentStorage cs;
        rc = ncmOpenContentStorage(&cs, NcmStorageId_SdCard);
        if (R_SUCCEEDED(rc)) {
            std::vector<Content> written;
            bool upToDate = false;
            rc = install(&cs, f, entries, *meta, tid, written, upToDate, progress);
            for (const auto &c : written) ncmContentStorageDeletePlaceHolder(&cs, &c.placeholder);
            ncmContentStorageClose(&cs);
            if (R_SUCCEEDED(rc) && upToDate) status = NspStatus::UpToDate;
        }
        if (R_SUCCEEDED(rc)) {
            snprintf(s, sizeof(s), status == NspStatus::UpToDate ? "da co ban v%ld" : "da cai ban v%ld", version);
            if (status != NspStatus::UpToDate) status = NspStatus::Installed;
        } else if (rc == BadNsp) snprintf(s, sizeof(s), "file NSP hong hoac khong dung loai");
        else if (rc == ReadError) snprintf(s, sizeof(s), "loi doc the khi cai");
        else snprintf(s, sizeof(s), "loi 0x%x (%04d-%04d)", rc, 2000 + R_MODULE(rc), R_DESCRIPTION(rc));
    ncmExit();
    fclose(f);
    message = s;
    return status;
}
