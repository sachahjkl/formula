// Windows x86-64 platform layer behind system.h. Declares the required Win32
// imports directly without including <windows.h> so the unity build stays free
// of Windows macro collisions. Reserved arenas commit 64 KiB chunks on first
// touch via a Vectored Exception Handler, matching Linux mmap(MAP_NORESERVE)
// so large sparse tables (such as source_create's 5.5 GiB virtual arrays) cost
// no physical commit charge until written.
#include "system.h"
#include "arena.h"

int formula_main(int argument_count, char **argument_values);

#define WIN_API __declspec(dllimport)
#define WIN_INVALID_HANDLE ((void *)(i64)-1)
#define WIN_INVALID_FILE_ATTRIBUTES ((u32)0xFFFFFFFFu)
#define WIN_TLS_OUT_OF_INDEXES 0xFFFFFFFFu
#define WIN_INFINITE 0xFFFFFFFFu
#define WIN_EXCEPTION_ACCESS_VIOLATION 0xC0000005u
#define WIN_EXCEPTION_CONTINUE_EXECUTION (-1)
#define WIN_EXCEPTION_CONTINUE_SEARCH 0

enum {
    WIN_STD_OUTPUT_HANDLE = 0xFFFFFFF5u,
    WIN_STD_ERROR_HANDLE = 0xFFFFFFF4u,
    WIN_GENERIC_READ = 0x80000000u,
    WIN_GENERIC_WRITE = 0x40000000u,
    WIN_FILE_SHARE_READ = 0x00000001u,
    WIN_FILE_SHARE_WRITE = 0x00000002u,
    WIN_FILE_SHARE_DELETE = 0x00000004u,
    WIN_CREATE_ALWAYS = 2u,
    WIN_OPEN_EXISTING = 3u,
    WIN_FILE_ATTRIBUTE_DIRECTORY = 0x00000010u,
    WIN_FILE_ATTRIBUTE_NORMAL = 0x00000080u,
    WIN_MEM_COMMIT = 0x00001000u,
    WIN_MEM_RESERVE = 0x00002000u,
    WIN_MEM_RELEASE = 0x00008000u,
    WIN_PAGE_NOACCESS = 0x01u,
    WIN_PAGE_READONLY = 0x02u,
    WIN_PAGE_READWRITE = 0x04u,
    WIN_PAGE_EXECUTE_READ = 0x20u,
    WIN_PAGE_EXECUTE_READWRITE = 0x40u,
    WIN_STACK_SIZE_PARAM_IS_A_RESERVATION = 0x00010000u,
    WIN_ENABLE_VIRTUAL_TERMINAL_PROCESSING = 0x0004u,
    WIN_CP_UTF8 = 65001u,
};

typedef struct Win_Find_Data_W {
    u32 file_attributes;
    u32 creation_time[2];
    u32 last_access_time[2];
    u32 last_write_time[2];
    u32 file_size_high;
    u32 file_size_low;
    u32 reserved0;
    u32 reserved1;
    u16 file_name[260];
    u16 alternate_file_name[14];
} Win_Find_Data_W;

typedef struct Win_System_Info {
    u32 oem_id;
    u32 page_size;
    void *minimum_application_address;
    void *maximum_application_address;
    u64 active_processor_mask;
    u32 number_of_processors;
    u32 processor_type;
    u32 allocation_granularity;
    u16 processor_level;
    u16 processor_revision;
} Win_System_Info;

typedef struct Win_Exception_Record {
    u32 exception_code;
    u32 exception_flags;
    struct Win_Exception_Record *exception_record;
    void *exception_address;
    u32 number_parameters;
    u32 padding;
    u64 exception_information[15];
} Win_Exception_Record;

typedef struct Win_Exception_Pointers {
    Win_Exception_Record *exception_record;
    void *context_record;
} Win_Exception_Pointers;

typedef u32 (*Win_Thread_Proc)(void *parameter);
typedef i32 (*Win_Vectored_Handler)(Win_Exception_Pointers *info);

WIN_API void *VirtualAlloc(void *address, u64 size, u32 allocation_type, u32 protection);
WIN_API i32 VirtualFree(void *address, u64 size, u32 free_type);
WIN_API i32 VirtualProtect(void *address, u64 size, u32 new_protection, u32 *old_protection);
WIN_API void *AddVectoredExceptionHandler(u32 first, Win_Vectored_Handler handler);
WIN_API void *CreateFileW(const u16 *file_name, u32 desired_access, u32 share_mode, void *security_attributes, u32 creation_disposition, u32 flags_and_attributes, void *template_file);
WIN_API i32 ReadFile(void *file_handle, void *buffer, u32 bytes_to_read, u32 *bytes_read, void *overlapped);
WIN_API i32 WriteFile(void *file_handle, const void *buffer, u32 bytes_to_write, u32 *bytes_written, void *overlapped);
WIN_API i32 CloseHandle(void *object_handle);
WIN_API u32 GetFileAttributesW(const u16 *file_name);
WIN_API i32 GetFileSizeEx(void *file_handle, i64 *file_size);
WIN_API i32 CreateDirectoryW(const u16 *path_name, void *security_attributes);
WIN_API void *FindFirstFileW(const u16 *file_name, Win_Find_Data_W *find_file_data);
WIN_API i32 FindNextFileW(void *find_file, Win_Find_Data_W *find_file_data);
WIN_API i32 FindClose(void *find_file);
WIN_API u32 GetModuleFileNameW(void *module_handle, u16 *file_name, u32 size);
WIN_API void *GetModuleHandleA(const char *module_name);
WIN_API void *LoadLibraryA(const char *library_file_name);
WIN_API void *GetProcAddress(void *module_handle, const char *procedure_name);
WIN_API u32 GetEnvironmentVariableA(const char *name, char *buffer, u32 size);
WIN_API void *GetStdHandle(u32 standard_device);
WIN_API i32 GetConsoleMode(void *console_handle, u32 *mode);
WIN_API i32 SetConsoleMode(void *console_handle, u32 mode);
WIN_API void *CreateThread(void *security_attributes, u64 stack_size, Win_Thread_Proc start_address, void *parameter, u32 creation_flags, u32 *thread_id);
WIN_API u32 TlsAlloc(void);
WIN_API void *TlsGetValue(u32 tls_index);
WIN_API i32 TlsSetValue(u32 tls_index, void *tls_value);
WIN_API i32 WaitOnAddress(volatile void *address, void *compare_address, u64 address_size, u32 milliseconds);
WIN_API void WakeByAddressSingle(void *address);
WIN_API void WakeByAddressAll(void *address);
WIN_API void GetSystemInfo(Win_System_Info *system_info);
WIN_API i32 QueryPerformanceCounter(i64 *counter);
WIN_API i32 QueryPerformanceFrequency(i64 *frequency);
WIN_API void ExitProcess(u32 exit_code);
WIN_API i32 MultiByteToWideChar(u32 code_page, u32 flags, const char *multi_byte, i32 multi_byte_count, u16 *wide_char, i32 wide_char_count);
WIN_API i32 WideCharToMultiByte(u32 code_page, u32 flags, const u16 *wide_char, i32 wide_char_count, char *multi_byte, i32 multi_byte_count, const char *default_char, i32 *used_default_char);

typedef struct Win_Reserved_Range {
    volatile u64 base;
    volatile u64 end;
} Win_Reserved_Range;

#define WIN_RESERVED_RANGES_MOST 4096
static Win_Reserved_Range win_reserved_ranges[WIN_RESERVED_RANGES_MOST];
static volatile u32 win_ranges_lock;
static volatile u32 win_veh_installed;

static void win_lock_acquire(volatile u32 *lock) {
    while (__sync_lock_test_and_set(lock, 1u) != 0u) {
    }
}

static void win_lock_release(volatile u32 *lock) {
    __sync_lock_release(lock);
}

static void win_hex_write(int stream, u64 value) {
    static const u8 digits[16] = "0123456789abcdef";
    u8 buffer[18];
    buffer[0] = '0';
    buffer[1] = 'x';
    for (u32 i = 0; i < 16; i++) {
        buffer[2 + i] = digits[(value >> ((15 - i) * 4)) & 15u];
    }
    system_write(stream, (Text){buffer, 18});
}

static i32 win_arena_exception_handler(Win_Exception_Pointers *info) {
    i32 result = WIN_EXCEPTION_CONTINUE_SEARCH;
    Win_Exception_Record *record = info->exception_record;
    if (record->exception_code == WIN_EXCEPTION_ACCESS_VIOLATION && record->number_parameters >= 2) {
        u64 fault_address = record->exception_information[1];
        u64 range_base = 0;
        u64 range_end = 0;
        for (u32 i = 0; i < WIN_RESERVED_RANGES_MOST; i++) {
            u64 base = win_reserved_ranges[i].base;
            u64 end = win_reserved_ranges[i].end;
            if (base != 0 && fault_address >= base && fault_address < end) {
                range_base = base;
                range_end = end;
                break;
            }
        }
        if (range_base != 0) {
            u64 chunk = (u64)1 << 16; // 64 KiB on-demand commit
            u64 commit_start = fault_address & ~(chunk - 1);
            if (commit_start < range_base) commit_start = range_base;
            u64 commit_size = chunk;
            if (commit_start + commit_size > range_end) commit_size = range_end - commit_start;
            if (VirtualAlloc((void *)commit_start, commit_size, WIN_MEM_COMMIT, WIN_PAGE_READWRITE) != NULL) {
                result = WIN_EXCEPTION_CONTINUE_EXECUTION;
            }
        } else {
            u64 image_base = (u64)GetModuleHandleA(NULL);
            u64 rip = (u64)record->exception_address;
            system_write(SYSTEM_ERROR, TEXT("formula: unhandled access violation at rip="));
            win_hex_write(SYSTEM_ERROR, rip);
            system_write(SYSTEM_ERROR, TEXT(" rva="));
            win_hex_write(SYSTEM_ERROR, rip >= image_base ? rip - image_base : 0);
            system_write(SYSTEM_ERROR, TEXT(" address="));
            win_hex_write(SYSTEM_ERROR, fault_address);
            system_write(SYSTEM_ERROR, TEXT(" access="));
            win_hex_write(SYSTEM_ERROR, record->exception_information[0]);
            system_write(SYSTEM_ERROR, TEXT("\n"));
        }
    }
    return result;
}

static void win_veh_ensure(void) {
    if (win_veh_installed == 0) {
        win_lock_acquire(&win_ranges_lock);
        if (win_veh_installed == 0) {
            AddVectoredExceptionHandler(1, win_arena_exception_handler);
            win_veh_installed = 1;
        }
        win_lock_release(&win_ranges_lock);
    }
}

static u32 win_tls_index = WIN_TLS_OUT_OF_INDEXES;

static void win_tls_ensure(void) {
    if (win_tls_index == WIN_TLS_OUT_OF_INDEXES) {
        win_tls_index = TlsAlloc();
    }
}

typedef struct Win_Thread_Start {
    void (*procedure)(void *);
    void *argument;
    void *thread_pointer;
    System_Thread *thread;
} Win_Thread_Start;

static Win_Thread_Start win_thread_starts[64];
static volatile u32 win_thread_slot;

static u32 win_thread_trampoline(void *raw) {
    Win_Thread_Start *start = (Win_Thread_Start *)raw;
    win_tls_ensure();
    TlsSetValue(win_tls_index, start->thread_pointer);
    start->procedure(start->argument);
    start->thread->id = 0;
    WakeByAddressAll((void *)&start->thread->id);
    return 0;
}

bool system_thread_start(System_Thread *thread, void (*procedure)(void *), void *argument, u8 *stack_top, void *thread_pointer) {
    (void)stack_top;
    win_tls_ensure();
    bool result = false;
    u32 slot = system_atomic_add(&win_thread_slot, 1);
    if (slot < COUNT_OF(win_thread_starts)) {
        Win_Thread_Start *start = &win_thread_starts[slot];
        start->procedure = procedure;
        start->argument = argument;
        start->thread_pointer = thread_pointer;
        start->thread = thread;
        thread->id = 1;
        void *handle = CreateThread(NULL, (u64)16u * 1024u * 1024u, win_thread_trampoline, start, WIN_STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (handle != NULL) {
            CloseHandle(handle);
            result = true;
        } else {
            thread->id = 0;
        }
    }
    return result;
}

void system_thread_join(System_Thread *thread) {
    u32 id = thread->id;
    while (id != 0) {
        system_wait(&thread->id, id);
        id = thread->id;
    }
}

void system_wait(volatile u32 *address, u32 expected) {
    u32 compare = expected;
    WaitOnAddress((volatile void *)address, &compare, 4, WIN_INFINITE);
}

void system_wake(volatile u32 *address, u32 count) {
    if (count == 1) WakeByAddressSingle((void *)address);
    else WakeByAddressAll((void *)address);
}

u32 system_atomic_add(volatile u32 *address, u32 value) {
    u32 result = __sync_fetch_and_add(address, value);
    return result;
}

void *system_thread_pointer(void) {
    win_tls_ensure();
    void *result = TlsGetValue(win_tls_index);
    return result;
}

void system_thread_pointer_set(void *pointer) {
    win_tls_ensure();
    TlsSetValue(win_tls_index, pointer);
}

u32 system_processor_count(void) {
    Win_System_Info info = {0};
    GetSystemInfo(&info);
    u32 result = info.number_of_processors == 0 ? 1 : info.number_of_processors;
    return result;
}

static void win_commit_if_reserved(const void *address, u64 size) {
    if (address != NULL && size > 0) {
        u64 start = (u64)address;
        u64 end = start + size;
        for (u32 i = 0; i < WIN_RESERVED_RANGES_MOST; i++) {
            u64 base = win_reserved_ranges[i].base;
            u64 range_end = win_reserved_ranges[i].end;
            if (base != 0 && start >= base && end <= range_end) {
                VirtualAlloc((void *)start, size, WIN_MEM_COMMIT, WIN_PAGE_READWRITE);
                break;
            }
        }
    }
}

void *system_reserve(u64 size) {
    win_veh_ensure();
    void *result = VirtualAlloc(NULL, size, WIN_MEM_RESERVE, WIN_PAGE_NOACCESS);
    if (result != NULL) {
        bool stored = false;
        win_lock_acquire(&win_ranges_lock);
        for (u32 i = 0; i < WIN_RESERVED_RANGES_MOST && !stored; i++) {
            if (win_reserved_ranges[i].base == 0) {
                win_reserved_ranges[i].end = (u64)result + size;
                __sync_synchronize();
                win_reserved_ranges[i].base = (u64)result;
                stored = true;
            }
        }
        win_lock_release(&win_ranges_lock);
        if (!stored) {
            VirtualFree(result, 0, WIN_MEM_RELEASE);
            result = NULL;
        }
    }
    return result;
}

void system_commit(void *address, u64 size) {
    if (address != NULL && size > 0) {
        VirtualAlloc(address, size, WIN_MEM_COMMIT, WIN_PAGE_READWRITE);
    }
}

void system_release(void *address, u64 size) {
    (void)size;
    if (address != NULL) {
        win_lock_acquire(&win_ranges_lock);
        for (u32 i = 0; i < WIN_RESERVED_RANGES_MOST; i++) {
            if (win_reserved_ranges[i].base == (u64)address) {
                win_reserved_ranges[i].base = 0;
                __sync_synchronize();
                win_reserved_ranges[i].end = 0;
                break;
            }
        }
        win_lock_release(&win_ranges_lock);
        VirtualFree(address, 0, WIN_MEM_RELEASE);
    }
}

void *system_code_memory(u64 size) {
    void *result = VirtualAlloc(NULL, size, WIN_MEM_COMMIT | WIN_MEM_RESERVE, WIN_PAGE_READWRITE);
    return result;
}

bool system_memory_protect(void *address, u64 size, bool execute, bool write) {
    bool result = true;
    if (size > 0) {
        u32 protection = execute ? (write ? WIN_PAGE_EXECUTE_READWRITE : WIN_PAGE_EXECUTE_READ)
                                 : (write ? WIN_PAGE_READWRITE : WIN_PAGE_READONLY);
        u32 old_protection = 0;
        result = VirtualProtect(address, size, protection, &old_protection) != 0;
    }
    return result;
}

void *system_foreign_symbol(Text name) {
    static const char *const dll_names[] = {
        "kernel32.dll",
        "user32.dll",
        "gdi32.dll",
        "ws2_32.dll",
        "advapi32.dll",
        "shell32.dll",
        "ole32.dll",
        "ucrtbase.dll",
    };
    static void *dll_handles[COUNT_OF(dll_names)];
    void *result = NULL;
    if (name.count > 0 && name.count < 255) {
        char symbol[256];
        memcpy(symbol, name.bytes, name.count);
        symbol[name.count] = 0;
        for (u32 i = 0; i < COUNT_OF(dll_names) && result == NULL; i++) {
            if (dll_handles[i] == NULL) dll_handles[i] = LoadLibraryA(dll_names[i]);
            if (dll_handles[i] != NULL) result = GetProcAddress(dll_handles[i], symbol);
        }
    }
    return result;
}

void system_linux_slots_bind(void *table) {
    (void)table;
}

static u32 win_utf8_to_wide(Text path, u16 *wide, u32 capacity, bool slash_to_backslash) {
    u32 result = 0;
    if (path.count > 0 && path.count < 0x7FFFFFFFu && capacity > 1) {
        i32 count = MultiByteToWideChar(WIN_CP_UTF8, 0, (const char *)path.bytes, (i32)path.count, wide, (i32)(capacity - 1));
        if (count > 0) {
            wide[count] = 0;
            if (slash_to_backslash) {
                for (i32 i = 0; i < count; i++) {
                    if (wide[i] == '/') wide[i] = '\\';
                }
            }
            result = (u32)count;
        }
    }
    return result;
}

u64 system_executable_path(u8 *bytes, u64 capacity) {
    u16 wide[4096];
    u64 result = 0;
    u32 wide_count = GetModuleFileNameW(NULL, wide, COUNT_OF(wide));
    if (wide_count > 0 && wide_count < COUNT_OF(wide) && capacity > 1) {
        i32 count = WideCharToMultiByte(WIN_CP_UTF8, 0, wide, (i32)wide_count, (char *)bytes, (i32)(capacity - 1), NULL, NULL);
        if (count > 0) {
            for (i32 i = 0; i < count; i++) {
                if (bytes[i] == '\\') bytes[i] = '/';
            }
            bytes[count] = 0;
            result = (u64)count;
        }
    }
    return result;
}

bool system_directory_exists(Text path) {
    bool result = false;
    u16 wide[4096];
    u32 wide_count = win_utf8_to_wide(path, wide, COUNT_OF(wide), true);
    if (wide_count > 0) {
        u32 attributes = GetFileAttributesW(wide);
        result = attributes != WIN_INVALID_FILE_ATTRIBUTES && (attributes & WIN_FILE_ATTRIBUTE_DIRECTORY) != 0;
    }
    return result;
}

u64 system_env_get(const char *name, u8 *bytes, u64 capacity) {
    u64 result = 0;
    if (capacity > 1) {
        u32 count = GetEnvironmentVariableA(name, (char *)bytes, (u32)(capacity - 1));
        if (count > 0 && (u64)count < capacity) {
            for (u32 i = 0; i < count; i++) {
                if (bytes[i] == '\\') bytes[i] = '/';
            }
            result = (u64)count;
        }
    }
    return result;
}

bool system_file_read(Arena *arena, Text path, Text *content) {
    u16 wide[4096];
    bool result = false;
    u32 wide_count = win_utf8_to_wide(path, wide, COUNT_OF(wide), true);
    if (wide_count > 0) {
        void *handle = CreateFileW(wide, WIN_GENERIC_READ, WIN_FILE_SHARE_READ | WIN_FILE_SHARE_WRITE | WIN_FILE_SHARE_DELETE, NULL, WIN_OPEN_EXISTING, WIN_FILE_ATTRIBUTE_NORMAL, NULL);
        if (handle != WIN_INVALID_HANDLE) {
            i64 size = 0;
            if (GetFileSizeEx(handle, &size) != 0 && size >= 0) {
                // 64 bytes of zero after the end: the lexer reads past the last byte.
                // Kernel ReadFile does not trigger user-mode VEH, so pre-commit the
                // destination pages explicitly.
                u8 *bytes = arena_push(arena, (u64)size + 64, 64);
                bool ok = VirtualAlloc(bytes, (u64)size + 64, WIN_MEM_COMMIT, WIN_PAGE_READWRITE) != NULL;
                u64 done = 0;
                while (done < (u64)size && ok) {
                    u64 remaining = (u64)size - done;
                    u32 chunk = remaining > 0x40000000u ? 0x40000000u : (u32)remaining;
                    u32 read_count = 0;
                    if (ReadFile(handle, bytes + done, chunk, &read_count, NULL) == 0 || read_count == 0) ok = false;
                    else done += read_count;
                }
                if (ok) {
                    memset(bytes + size, 0, 64);
                    *content = (Text){bytes, (u64)size};
                    result = true;
                }
            }
            CloseHandle(handle);
        }
    }
    return result;
}

bool system_file_write(Text path, Text content, bool executable) {
    (void)executable;
    u16 wide[4096];
    bool result = false;
    u32 wide_count = win_utf8_to_wide(path, wide, COUNT_OF(wide), true);
    if (wide_count > 0) {
        u32 start = wide_count >= 2 && wide[1] == ':' ? 3u : 1u;
        for (u32 i = start; i < wide_count; i++) {
            if (wide[i] == '\\') {
                wide[i] = 0;
                CreateDirectoryW(wide, NULL);
                wide[i] = '\\';
            }
        }
        void *handle = CreateFileW(wide, WIN_GENERIC_WRITE, 0, NULL, WIN_CREATE_ALWAYS, WIN_FILE_ATTRIBUTE_NORMAL, NULL);
        if (handle != WIN_INVALID_HANDLE) {
            win_commit_if_reserved(content.bytes, content.count);
            u64 done = 0;
            bool ok = true;
            while (done < content.count && ok) {
                u64 remaining = content.count - done;
                u32 chunk = remaining > 0x40000000u ? 0x40000000u : (u32)remaining;
                u32 written = 0;
                if (WriteFile(handle, content.bytes + done, chunk, &written, NULL) == 0 || written == 0) ok = false;
                else done += written;
            }
            CloseHandle(handle);
            result = ok;
        }
    }
    return result;
}

bool system_folder_list(Arena *arena, Text path, Text **names, u32 *count) {
    u16 pattern[4096];
    bool result = false;
    u32 wide_count = win_utf8_to_wide(path, pattern, COUNT_OF(pattern) - 3, true);
    if (wide_count > 0) {
        if (pattern[wide_count - 1] != '\\') pattern[wide_count++] = '\\';
        pattern[wide_count++] = '*';
        pattern[wide_count] = 0;

        Win_Find_Data_W data;
        void *find_handle = FindFirstFileW(pattern, &data);
        if (find_handle != WIN_INVALID_HANDLE) {
            u32 capacity = 64;
            Text *list = ARENA_PUSH_ARRAY(arena, Text, capacity);
            u32 found = 0;
            i32 has_entry = 1;
            while (has_entry != 0) {
                u32 name_wide_len = 0;
                while (name_wide_len < 260 && data.file_name[name_wide_len] != 0) name_wide_len++;
                u8 utf8[1024];
                i32 utf8_len = WideCharToMultiByte(WIN_CP_UTF8, 0, data.file_name, (i32)name_wide_len, (char *)utf8, (i32)sizeof(utf8), NULL, NULL);
                if (utf8_len > 0) {
                    Text entry = {utf8, (u64)utf8_len};
                    if (!text_equal(entry, TEXT(".")) && !text_equal(entry, TEXT(".."))) {
                        if (found == capacity) {
                            Text *larger = ARENA_PUSH_ARRAY(arena, Text, capacity * 2);
                            memcpy(larger, list, sizeof(Text) * capacity);
                            list = larger;
                            capacity *= 2;
                        }
                        u8 *copy = arena_push(arena, entry.count, 1);
                        memcpy(copy, entry.bytes, entry.count);
                        list[found++] = (Text){copy, entry.count};
                    }
                }
                has_entry = FindNextFileW(find_handle, &data);
            }
            FindClose(find_handle);
            // Sort by raw UTF-8 bytes to match Linux deterministic order.
            for (u32 i = 1; i < found; i++) {
                Text key = list[i];
                u32 j = i;
                while (j > 0) {
                    Text other = list[j - 1];
                    u64 shorter = other.count < key.count ? other.count : key.count;
                    int order = memcmp(other.bytes, key.bytes, shorter);
                    if (order < 0 || (order == 0 && other.count <= key.count)) break;
                    list[j] = other;
                    j--;
                }
                list[j] = key;
            }
            *names = list;
            *count = found;
            result = true;
        }
    }
    return result;
}

void system_write(int stream, Text text) {
    void *handle = GetStdHandle(stream == SYSTEM_ERROR ? WIN_STD_ERROR_HANDLE : WIN_STD_OUTPUT_HANDLE);
    if (handle != NULL && handle != WIN_INVALID_HANDLE) {
        win_commit_if_reserved(text.bytes, text.count);
        u64 done = 0;
        bool ok = true;
        while (done < text.count && ok) {
            u64 remaining = text.count - done;
            u32 chunk = remaining > 0x40000000u ? 0x40000000u : (u32)remaining;
            u32 written = 0;
            if (WriteFile(handle, text.bytes + done, chunk, &written, NULL) == 0 || written == 0) ok = false;
            else done += written;
        }
    }
}

bool system_stream_is_terminal(int stream) {
    void *handle = GetStdHandle(stream == SYSTEM_ERROR ? WIN_STD_ERROR_HANDLE : WIN_STD_OUTPUT_HANDLE);
    u32 mode = 0;
    bool result = false;
    if (handle != NULL && handle != WIN_INVALID_HANDLE && GetConsoleMode(handle, &mode) != 0) {
        if ((mode & WIN_ENABLE_VIRTUAL_TERMINAL_PROCESSING) == 0) {
            SetConsoleMode(handle, mode | WIN_ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
        result = true;
    }
    return result;
}

u64 system_clock_nanoseconds(void) {
    i64 frequency = 0;
    i64 counter = 0;
    u64 result = 0;
    if (QueryPerformanceFrequency(&frequency) != 0 && frequency > 0 && QueryPerformanceCounter(&counter) != 0 && counter >= 0) {
        u64 seconds = (u64)counter / (u64)frequency;
        u64 remainder = (u64)counter % (u64)frequency;
        result = seconds * 1000000000ULL + (remainder * 1000000000ULL) / (u64)frequency;
    }
    return result;
}

void system_exit(int code) {
    ExitProcess((u32)code);
    for (;;) {
    }
}

int main(int argument_count, char **argument_values) {
    int result = formula_main(argument_count, argument_values);
    return result;
}
