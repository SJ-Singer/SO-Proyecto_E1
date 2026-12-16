#include "mmu.h"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <random>

// Instancia global única de la MMU
MMU mmu;

MMU::MMU() : current_policy(ReplPolicy::FIFO) {
    ram.reserve(NUM_FRAMES);
    for (int i = 0; i < NUM_FRAMES; ++i) {
        ram.emplace_back(i);
    }
}

std::string MMU::policyToString() const {
    return (current_policy == ReplPolicy::FIFO) ? "FIFO" : "LRU";
}

void MMU::registerProcess(int pid, const std::string& name, int size_kb, int burst_time) {
    PageTable pt;
    pt.pid = pid;
    pt.process_name = name;
    pt.size_kb = size_kb;
    pt.total_pages = static_cast<int>(std::ceil(static_cast<double>(size_kb) / PAGE_SIZE_KB));
    pt.resident_count = 0;

    // Inicializar todas las entradas con Bit de Presencia en 0
    pt.entries.resize(pt.total_pages);

    // Generar secuencia aleatoria de referencias de longitud burst_time en [0, total_pages - 1]
    pt.ref_string.reserve(burst_time);
    static std::random_device rd;
    static std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, pt.total_pages - 1);

    for (int i = 0; i < burst_time; ++i) {
        pt.ref_string.push_back(dist(gen));
    }

    page_tables[pid] = std::move(pt);
}

void MMU::freeProcessFrames(int pid) {
    // 1. Liberar marcos en la RAM física
    for (Frame& frame : ram) {
        if (!frame.is_free && frame.pid == pid) {
            frame.is_free = true;
            frame.pid = -1;
            frame.page_number = -1;
        }
    }

    // 2. Actualizar la Tabla de Páginas del proceso (Bit de Presencia a 0)
    auto it = page_tables.find(pid);
    if (it != page_tables.end()) {
        PageTable& pt = it->second;
        for (PageTableEntry& entry : pt.entries) {
            entry.present = false;
            entry.frame_number = -1;
        }
        pt.resident_count = 0;
    }
}

void MMU::printMemoryMap() const {
    int occupied = 0;
    for (const Frame& f : ram) {
        if (!f.is_free) occupied++;
    }

    std::cout << "\nMAPA DE MEMORIA PRINCIPAL (" << RAM_SIZE_KB << " KB / "
              << NUM_FRAMES << " Marcos de " << PAGE_SIZE_KB << " KB)\n";
    std::cout << "Política de Reemplazo: " << policyToString()
              << " | Conjunto Residente: " << MAX_RESIDENT_FRAMES << " marcos\n";

    // Impresión en dos columnas (Marcos 00-03 a la izquierda, 04-07 a la derecha)
    int half = NUM_FRAMES / 2;
    for (int i = 0; i < half; ++i) {
        const Frame& left = ram[i];
        const Frame& right = ram[i + half];

        std::string left_str = left.is_free
            ? "[FREE]"
            : "[PID " + std::to_string(left.pid) + " Pág " + std::to_string(left.page_number) + "]";

        std::string right_str = right.is_free
            ? "[FREE]"
            : "[PID " + std::to_string(right.pid) + " Pág " + std::to_string(right.page_number) + "]";

        std::cout << "Marco " << std::setw(2) << std::setfill('0') << left.frame_id << std::setfill(' ')
                  << ": " << std::left << std::setw(18) << left_str
                  << "Marco " << std::setw(2) << std::setfill('0') << right.frame_id << std::setfill(' ')
                  << ": " << right_str << "\n";
    }

    double pct = (static_cast<double>(occupied) / NUM_FRAMES) * 100.0;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Marcos Ocupados: " << occupied << " / " << NUM_FRAMES << " (" << pct << "%)\n\n";
}

void MMU::printPageTable(int pid) const {
    auto it = page_tables.find(pid);
    if (it == page_tables.end()) {
        std::cout << "[ERROR]: No existe tabla de páginas registrada para el PID " << pid << ".\n";
        return;
    }

    const PageTable& pt = it->second;

    std::cout << "\nTABLA DE PÁGINAS - Proceso: " << pt.process_name << " (PID: " << pt.pid << ")\n";
    std::cout << "Tamaño: " << pt.size_kb << " KB | Total Páginas: " << pt.total_pages
              << " | Marcos: " << pt.resident_count << "/" << MAX_RESIDENT_FRAMES << "\n";

    std::cout << "Secuencia Generada (" << pt.ref_string.size() << " ticks): [";
    for (size_t i = 0; i < pt.ref_string.size(); ++i) {
        std::cout << pt.ref_string[i];
        if (i + 1 < pt.ref_string.size()) std::cout << ", ";
    }
    std::cout << "]\n";

    std::cout << std::left
              << std::setw(14) << "Pág. Lógica" << "| "
              << std::setw(14) << "Marco Físico" << "| "
              << std::setw(19) << "Bit Presencia (P)" << "| "
              << "Info (Carga/Uso)\n";
    std::cout << "-------------------------------------------------------------------\n";

    for (int i = 0; i < pt.total_pages; ++i) {
        const PageTableEntry& e = pt.entries[i];
        std::string frame_str = e.present ? std::to_string(e.frame_number) : "-";
        std::string info_str = "No cargada";

        if (e.present) {
            if (current_policy == ReplPolicy::FIFO) {
                info_str = "Tick carga: " + std::to_string(e.load_tick);
            } else {
                info_str = "Último uso: " + std::to_string(e.last_used_tick);
            }
        }

        std::cout << std::left
                  << std::setw(14) << i << "| "
                  << std::setw(14) << frame_str << "| "
                  << std::setw(19) << (e.present ? 1 : 0) << "| "
                  << info_str << "\n";
    }
    std::cout << "\n";
}



void MMU::cleanup() {
    for (Frame& f : ram) {
        f.is_free = true;
        f.pid = -1;
        f.page_number = -1;
    }
    page_tables.clear();
}

void MMU::printPageFaults() const {
    std::cout << "[INFO]: Historial de Page Faults pendiente de integración por el módulo de reemplazo.\n";
}