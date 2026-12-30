#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <libproc.h>

// These sizes and offsets in bytes describe the Apple Silicon records in sys/proc_info.h.
#define CHECK_RECORD(record, bytes) \
    enum { record##_bytes = bytes }; \
    _Static_assert(sizeof(struct record) == record##_bytes, #record " size"); \
    _Static_assert(_Alignof(struct record) == _Alignof(uint64_t), #record " alignment")

#define CHECK_FIELD(record, field, type, offset) \
    enum { record##_##field##_offset = offset }; \
    _Static_assert(_Generic(((struct record *)0)->field, type: 1, default: 0), #field " type"); \
    _Static_assert(offsetof(struct record, field) == record##_##field##_offset, #field " offset")

#define CHECK_NAME(record, field, bytes) \
    enum { field##_bytes = bytes }; \
    _Static_assert(_Generic(&((struct record *)0)->field, char (*)[field##_bytes]: 1, default: 0), #field " bytes")

_Static_assert(CHAR_MIN < 0, "Darwin arm64 uses signed char");
CHECK_RECORD(proc_bsdinfo, 136);
CHECK_FIELD(proc_bsdinfo, pbi_pid, uint32_t, 12);
CHECK_FIELD(proc_bsdinfo, pbi_ppid, uint32_t, 16);
CHECK_NAME(proc_bsdinfo, pbi_comm, 16);
CHECK_NAME(proc_bsdinfo, pbi_name, 32);
CHECK_FIELD(proc_bsdinfo, pbi_nice, int32_t, 116);
CHECK_FIELD(proc_bsdinfo, pbi_start_tvsec, uint64_t, 120);
CHECK_FIELD(proc_bsdinfo, pbi_start_tvusec, uint64_t, 128);

CHECK_RECORD(vinfo_stat, 136);
CHECK_FIELD(vinfo_stat, vst_dev, uint32_t, 0);
CHECK_FIELD(vinfo_stat, vst_mode, uint16_t, 4);
CHECK_FIELD(vinfo_stat, vst_ino, uint64_t, 8);
CHECK_RECORD(vnode_info, 152);
CHECK_FIELD(vnode_info, vi_stat, struct vinfo_stat, 0);
CHECK_FIELD(vnode_info, vi_fsid, fsid_t, 144);
CHECK_RECORD(vnode_info_path, 1176);
CHECK_FIELD(vnode_info_path, vip_vi, struct vnode_info, 0);
CHECK_NAME(vnode_info_path, vip_path, 1024);
_Static_assert(offsetof(struct vnode_info_path, vip_path) == vnode_info_bytes, "path follows the vnode record");
CHECK_RECORD(proc_vnodepathinfo, 2352);
CHECK_FIELD(proc_vnodepathinfo, pvi_cdir, struct vnode_info_path, 0);
CHECK_FIELD(proc_vnodepathinfo, pvi_rdir, struct vnode_info_path, vnode_info_path_bytes);
CHECK_RECORD(proc_regionwithpathinfo, 1272);
CHECK_FIELD(proc_regioninfo, pri_address, uint64_t, 80);
CHECK_FIELD(proc_regioninfo, pri_size, uint64_t, 88);
CHECK_FIELD(proc_regionwithpathinfo, prp_vip, struct vnode_info_path, 96);

_Static_assert(PROC_ALL_PIDS == 1, "list all processes");
_Static_assert(PROC_PIDTBSDINFO == 3, "read the BSD record");
_Static_assert(PROC_PIDREGIONPATHINFO == 8, "read a mapped file identity");
_Static_assert(PROC_PIDVNODEPATHINFO == 9, "read the directory records");
_Static_assert(PROC_PIDPATHINFO_MAXSIZE == 4096, "maximum executable path buffer in bytes");

// Function pointers check the libproc prototypes and retain the SDK symbol references.
int (*process_abi_list)(uint32_t, uint32_t, void *, int) = proc_listpids;
int (*process_abi_info)(int, int, uint64_t, void *, int) = proc_pidinfo;
int (*process_abi_path)(int, void *, uint32_t) = proc_pidpath;
