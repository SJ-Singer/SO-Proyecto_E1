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

// Políticas de reemplazo soportadas
enum class ReplPolicy {
    FIFO,
    LRU
};

// Representa un Marco Físico en la RAM
struct Frame {
    int frame_id;
    bool is_free;
    int pid;          // -1 si está libre
    int page_number;  // -1 si está libre

    Frame(int id) : frame_id(id), is_free(true), pid(-1), page_number(-1) {}
};

// Entrada individual en la Tabla de Páginas de un proceso
struct PageTableEntry {
    int frame_number;    // -1 si no está cargada en RAM
    bool present;        // Bit de Presencia (P): true (1) / false (0)
    int load_tick;       // Tick en que se cargó (para FIFO)
    int last_used_tick;  // Último tick de acceso (para LRU)

    PageTableEntry()
        : frame_number(-1), present(false), load_tick(-1), last_used_tick(-1) {}
};

// Tabla de Páginas desacoplada vinculada a un proceso por su PID
struct PageTable {
    int pid;
    std::string process_name;
    int size_kb;
    int total_pages;
    int resident_count;
    std::vector<PageTableEntry> entries;
    std::vector<int> ref_string; // Secuencia aleatoria de longitud burst_time

    PageTable() : pid(-1), size_kb(0), total_pages(0), resident_count(0) {}
};

// Gestor principal de la Unidad de Gestión de Memoria (MMU)
class MMU {
public:
    std::vector<Frame> ram;
    std::unordered_map<int, PageTable> page_tables;
    ReplPolicy current_policy;

    MMU();

    // Registra un proceso nuevo, calcula sus páginas y genera su secuencia aleatoria
    void registerProcess(int pid, const std::string& name, int size_kb, int burst_time);

    // Libera inmediatamente los marcos físicos al pasar el proceso a TERMINATED
    void freeProcessFrames(int pid);

    // Reportes formateados para la CLI
    void printMemoryMap() const;
    void printPageTable(int pid) const;
    void printPageFaults() const;

    // Limpieza general al salir del simulador
    void cleanup();

    // Auxiliar para convertir la política a texto
    std::string policyToString() const;
};

// Instancia global de la MMU (definida en mmu.cpp)
extern MMU mmu;

#endif // MMU_H