#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/mount.h>

// Each offset is a byte position in the Apple Silicon struct statfs from sys/mount.h.
#define CHECK_FIELD(field, type, offset) \
    enum { field##_offset = offset }; \
    _Static_assert(_Generic(((struct statfs *)0)->field, type: 1, default: 0), #field " type"); \
    _Static_assert(offsetof(struct statfs, field) == field##_offset, #field " offset")

#define CHECK_ARRAY(field, type, length, offset) \
    enum { field##_length = length, field##_offset = offset }; \
    _Static_assert(_Generic(&((struct statfs *)0)->field, type (*)[field##_length]: 1, default: 0), #field " type"); \
    _Static_assert(offsetof(struct statfs, field) == field##_offset, #field " offset")

enum { status_bytes = 2168, identity_words = 2 };
_Static_assert(sizeof(struct statfs) == status_bytes, "statfs size");
_Static_assert(_Alignof(struct statfs) == _Alignof(uint64_t), "statfs alignment");
_Static_assert(CHAR_MIN < 0, "signed char on Darwin arm64");
_Static_assert(_Generic(&((fsid_t *)0)->val, int32_t (*)[identity_words]: 1, default: 0), "fsid signed words");
_Static_assert(offsetof(fsid_t, val) == 0 && sizeof(fsid_t) == identity_words * sizeof(int32_t), "fsid layout");

CHECK_FIELD(f_bsize, uint32_t, 0);
CHECK_FIELD(f_iosize, int32_t, 4);
CHECK_FIELD(f_blocks, uint64_t, 8);
CHECK_FIELD(f_bfree, uint64_t, 16);
CHECK_FIELD(f_bavail, uint64_t, 24);
CHECK_FIELD(f_files, uint64_t, 32);
CHECK_FIELD(f_ffree, uint64_t, 40);
CHECK_FIELD(f_fsid, fsid_t, 48);
CHECK_FIELD(f_owner, uint32_t, 56);
CHECK_FIELD(f_type, uint32_t, 60);
CHECK_FIELD(f_flags, uint32_t, 64);
CHECK_FIELD(f_fssubtype, uint32_t, 68);
CHECK_ARRAY(f_fstypename, char, 16, 72);
CHECK_ARRAY(f_mntonname, char, 1024, 88);
CHECK_ARRAY(f_mntfromname, char, 1024, 1112);
CHECK_FIELD(f_flags_ext, uint32_t, 2136);
CHECK_ARRAY(f_reserved, uint32_t, 7, 2140);

_Static_assert(MNT_NOWAIT == 2, "cached mount statistics");
_Static_assert(MNT_RDONLY == 0x00000001, "read-only mount");
_Static_assert(MNT_LOCAL == 0x00001000, "local mount");
_Static_assert(MNT_ROOTFS == 0x00004000, "root filesystem");
_Static_assert(MNT_DONTBROWSE == 0x00100000, "mount excluded from browsing");

// Keep references so the object exposes the SDK's symbol spellings.
_Static_assert(_Generic(&statfs, int (*)(const char *, struct statfs *): 1, default: 0), "statfs prototype");
_Static_assert(_Generic(&fstatfs, int (*)(int, struct statfs *): 1, default: 0), "fstatfs prototype");
_Static_assert(_Generic(&getfsstat, int (*)(struct statfs *, int, int): 1, default: 0), "getfsstat prototype");
int (*mount_abi_statfs)(const char *, struct statfs *) = statfs;
int (*mount_abi_fstatfs)(int, struct statfs *) = fstatfs;
int (*mount_abi_getfsstat)(struct statfs *, int, int) = getfsstat;
