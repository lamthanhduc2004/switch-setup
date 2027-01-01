// Kiểu dữ liệu lấy từ Sphaira (GPL-3.0), https://github.com/NaGaa95/sphaira
#pragma once
#include <cstddef>
#include <span>
#include <switch.h>

namespace sphaira {
enum class CpuCoreMode : u8 { Three, Four };
enum class ForwarderAddressSpace : u8 { Bit32 = 0, Bit36 = 1, Bit32NoAlias = 2, Bit39 = 3 };
enum class ForwarderSvcDebugMode : u8 { Automatic, Enabled, Disabled };
} // namespace sphaira

namespace sphaira::keys {
struct Keys { u8 header_key[0x20]{}; };
} // namespace sphaira::keys

namespace sphaira {
struct CnmtHeader {
    u64 title_id;
    u32 title_version;
    u8 meta_type; // NcmContentMetaType
    u8 _0xD;
    NcmContentMetaHeader meta_header;
    u8 install_type; // NcmContentInstallType
    u8 _0x17;
    u32 required_sys_version;
    u8 _0x1C[0x4];
};
static_assert(sizeof(CnmtHeader) == 0x20);
} // namespace sphaira

namespace sphaira::ncm {
struct ContentStorageRecord {
    NcmContentMetaKey key;
    u8 storage_id;
    u8 padding[0x7];
};
} // namespace sphaira::ncm

namespace sphaira::nca {
#define NCA3_MAGIC 0x3341434E
#define NCA_SECTION_TOTAL 0x4
#define NCA_MEDIA_REAL(x)((u64(x) * 0x200))

enum DistributionType {
    DistributionType_System   = 0x0,
    DistributionType_GameCard = 0x1
};

enum ContentType {
    ContentType_Program    = 0x0,
    ContentType_Meta       = 0x1,
    ContentType_Control    = 0x2,
    ContentType_Manual     = 0x3,
    ContentType_Data       = 0x4,
    ContentType_PublicData = 0x5,
};

enum FileSystemType {
    FileSystemType_RomFS = 0x0,
    FileSystemType_PFS0  = 0x1
};

enum HashType {
    HashType_Auto                    = 0x0,
    HashType_HierarchicalSha256      = 0x2,
    HashType_HierarchicalIntegrity   = 0x3
};

enum EncryptionType {
    EncryptionType_Auto                  = 0x0,
    EncryptionType_None                  = 0x1,
    EncryptionType_AesXts                = 0x2,
    EncryptionType_AesCtr                = 0x3,
    EncryptionType_AesCtrEx              = 0x4,
    EncryptionType_AesCtrSkipLayerHash   = 0x5, // [14.0.0+]
    EncryptionType_AesCtrExSkipLayerHash = 0x6, // [14.0.0+]
};

struct SectionTableEntry {
    u32 media_start_offset; // divided by 0x200.
    u32 media_end_offset;   // divided by 0x200.
    u8 _0x8[0x4];           // unknown.
    u8 _0xC[0x4];           // unknown.

    auto IsValid() const -> bool {
        return media_start_offset && media_end_offset;
    }

    auto GetOffset() const -> u64 {
        return NCA_MEDIA_REAL(media_start_offset);
    }

    auto GetOffsetEnd() const -> u64 {
        return NCA_MEDIA_REAL(media_end_offset);
    }

    auto GetSize() const -> u64 {
        return GetOffsetEnd() - GetOffset();
    }
};

struct LayerRegion {
    u64 offset;
    u64 size;
};

struct HierarchicalSha256Data {
    u8 master_hash[0x20];
    u32 block_size;
    u32 layer_count;
    LayerRegion hash_layer;
    LayerRegion pfs0_layer;
    LayerRegion unused_layers[3];
    u8 _0x78[0x80];
};

#pragma pack(push, 1)
struct HierarchicalIntegrityVerificationLevelInformation {
    u64 logical_offset;
    u64 hash_data_size;
    u32 block_size; // log2
    u32 _0x14; // reserved
};

#pragma pack(pop)

struct InfoLevelHash {
    u32 max_layers;
    HierarchicalIntegrityVerificationLevelInformation levels[6];
    u8 signature_salt[0x20];
};

struct IntegrityMetaInfo {
    u32 magic; // IVFC
    u32 version;
    u32 master_hash_size;
    InfoLevelHash info_level_hash;
    u8 master_hash[0x20];
    u8 _0xE0[0x18];
};

struct BucketTreeHeader {
    u32 magic; // BKTR
    u32 version;
    u32 count;
    u8 _0xC[0x4];
};

struct PatchInfo {
    u64 indirect_offset;
    u64 indirect_size;
    BucketTreeHeader indirect_header;
    u64 aes_ctr_offset;
    u64 aes_ctr_size;
    BucketTreeHeader aes_ctr_header;
};

struct CompressionInfo {
    u64 table_offset;
    u64 table_size;
    BucketTreeHeader table_header;
    u8 _0x20[0x8];
};

struct FsHeader {
    u16 version;           // always 2.
    u8 fs_type;            // see FileSystemType.
    u8 hash_type;          // see HashType.
    u8 encryption_type;    // see EncryptionType.
    u8 metadata_hash_type;
    u8 _0x6[0x2];          // empty.

    union {
        HierarchicalSha256Data hierarchical_sha256_data;
        IntegrityMetaInfo integrity_meta_info; // used for romfs
    } hash_data;

    PatchInfo patch_info;
    u64 section_ctr;
    u8 spares_info[0x30];
    CompressionInfo compression_info;
    u8 meta_data_hash_data_info[0x30];
    u8 reserved[0x30];

    auto IsValid() const -> bool {
        return version == 2;
    }
};

struct SectionHeaderHash {
    u8 sha256[0x20];
};

struct KeyArea {
    u8 area[0x10];
};

struct Header {
    u8 rsa_fixed_key[0x100];
    u8 rsa_npdm[0x100];        // key from npdm.
    u32 magic;
    u8 distribution_type;      // see DistributionType.
    u8 content_type;           // see ContentType.
    u8 old_key_gen;            // see KeyGenerationOld.
    u8 kaek_index;             // see KeyAreaEncryptionKeyIndex.
    u64 size;
    u64 program_id;
    u32 context_id;
    union {
        u32 sdk_version;
        struct {
            u8 sdk_revision;
            u8 sdk_micro;
            u8 sdk_minor;
            u8 sdk_major;
        };
    };
    u8 key_gen;                // see KeyGeneration.
    u8 sig_key_gen;
    u8 _0x222[0xE];            // empty.
    FsRightsId rights_id;

    SectionTableEntry fs_table[NCA_SECTION_TOTAL];
    SectionHeaderHash fs_header_hash[NCA_SECTION_TOTAL];
    KeyArea key_area[NCA_SECTION_TOTAL];

    u8 _0x340[0xC0];           // empty.

    FsHeader fs_header[NCA_SECTION_TOTAL];

    auto IsValid() const -> bool {
        return magic == NCA3_MAGIC;
    }

    auto GetKeyGeneration() const -> u8 {
        if (old_key_gen < key_gen) {
            return key_gen;
        } else {
            return old_key_gen;
        }
    }

    void SetKeyGeneration(u8 key_generation) {
        if (key_generation <= 0x2) {
            old_key_gen = key_generation;
            key_gen = 0;
        } else {
            old_key_gen = 0x2;
            key_gen = key_generation;
        }
    }

    auto GetSectionCount() const -> u8 {
        u8 count = 0;
        for (u32 i = 0; i < NCA_SECTION_TOTAL; i++) {
            if (!fs_header[i].IsValid() || !fs_table[i].IsValid()) {
                break;
            }
            count++;
        }
        return count;
    }
};

static_assert(sizeof(FsHeader) == 0x200);
static_assert(sizeof(Header) == 0xC00);
} // namespace sphaira::nca

namespace sphaira::npdm {

struct Meta {
    u32 magic; // "META"
    u32 signature_key_generation; // +9.0.0
    u32 _0x8;
    u8 flags;
    u8 _0xD;
    u8 main_thread_priority;
    u8 main_thread_core_num;
    u32 _0x10;
    u32 sys_resource_size; // +3.0.0
    u32 version;
    u32 main_thread_stack_size;
    char title_name[0x10];
    char product_code[0x10];
    u8 _0x40[0x30];
    u32 aci0_offset;
    u32 aci0_size;
    u32 acid_offset;
    u32 acid_size;
};

struct Acid {
    u8 rsa_sig[0x100];
    u8 rsa_pub[0x100];
    u32 magic; // "ACID"
    u32 size;
    u8 version;
    u8 _0x209[0x1];
    u8 _0x20A[0x2];
    u32 flags;
    u64 program_id_min;
    u64 program_id_max;
    u32 fac_offset;
    u32 fac_size;
    u32 sac_offset;
    u32 sac_size;
    u32 kac_offset;
    u32 kac_size;
    u8 _0x238[0x8];
};

struct Aci0 {
    u32 magic; // "ACI0"
    u8 _0x4[0xC];
    u64 program_id;
    u8 _0x18[0x8];
    u32 fac_offset;
    u32 fac_size;
    u32 sac_offset;
    u32 sac_size;
    u32 kac_offset;
    u32 kac_size;
    u8 _0x38[0x8];
};

} // namespace sphaira::npdm

namespace sphaira {

constexpr std::size_t NacpLanguageEntryCount = 16;

// libnx fdf3c870 renamed NacpStruct::lang to NacpStruct::lang_data.lang.
// The language-data block remains the first 0x3000 bytes of the binary NACP
// layout in both versions, so use that stable layout instead of either member
// name. Compressed HOS 21 language data must still be normalized before these
// entries are read.
static_assert(sizeof(NacpLanguageEntry) * NacpLanguageEntryCount == 0x3000);
static_assert(offsetof(NacpStruct, isbn) == 0x3000);

inline auto NacpLanguageEntries(NacpStruct& nacp) noexcept
    -> std::span<NacpLanguageEntry, NacpLanguageEntryCount> {
    return std::span<NacpLanguageEntry, NacpLanguageEntryCount>{
        reinterpret_cast<NacpLanguageEntry*>(&nacp), NacpLanguageEntryCount};
}

inline auto NacpLanguageEntries(const NacpStruct& nacp) noexcept
    -> std::span<const NacpLanguageEntry, NacpLanguageEntryCount> {
    return std::span<const NacpLanguageEntry, NacpLanguageEntryCount>{
        reinterpret_cast<const NacpLanguageEntry*>(&nacp), NacpLanguageEntryCount};
}

} // namespace sphaira
