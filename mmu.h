#ifndef MMU_H
#define MMU_H

#include <vector>
#include <string>
#include <unordered_map>

// --- CONSTANTES DE ARQUITECTURA DE MEMORIA (FASE II) ---
constexpr int RAM_SIZE_KB = 64;
constexpr int PAGE_SIZE_KB = 8;
constexpr int NUM_FRAMES = RAM_SIZE_KB / PAGE_SIZE_KB; // 8 marcos (0 al 7)
constexpr int MAX_RESIDENT_FRAMES = 3;                 // Límite local por proceso

enum class ReplPolicy {
    FIFO,
    LRU
};

struct Frame {
    int frame_id;
    bool is_free;
    int pid;          // -1 si está libre
    int page_number;  // -1 si está libre

    Frame(int id) : frame_id(id), is_free(true), pid(-1), page_number(-1) {}
};

struct PageTableEntry {
    int frame_number;    // -1 si no está cargada en RAM
    bool present;        // Bit de Presencia (P): true (1) / false (0)
    int load_tick;       // Tick en que se cargó (para FIFO)
    int last_used_tick;  // Último tick de acceso (para LRU)

    PageTableEntry()
        : frame_number(-1), present(false), load_tick(-1), last_used_tick(-1) {}
};

struct PageTable {
    int pid;
    std::string process_name;
    int size_kb;
    int total_pages;
    int resident_count;
    std::vector<PageTableEntry> entries;
    std::vector<int> ref_string;

    PageTable() : pid(-1), size_kb(0), total_pages(0), resident_count(0) {}
};

struct MemoryEvent {
    int tick;
    int pid;
    std::string process_name;
    int requested_page;
    bool is_hit;
    bool quota_full_fault;
    bool replaced;
    int assigned_frame;
    int victim_page;
    int victim_frame;
    ReplPolicy policy_used;
};

class MMU {
public:
    std::vector<Frame> ram;
    std::unordered_map<int, PageTable> page_tables;
    ReplPolicy current_policy;

    std::vector<MemoryEvent> event_log;
    int total_references;
    int total_hits;
    int total_faults;
    int total_replacements;

    MMU();

    void registerProcess(int pid, const std::string& name, int size_kb, int burst_time);
    void accessPage(int pid, int page_num, int current_tick);
    void freeProcessFrames(int pid);

    void printMemoryMap() const;
    void printPageTable(int pid) const;
    void printPageFaults() const;

    void cleanup();
    std::string policyToString() const;
};

extern MMU mmu;

#endif // MMU_H