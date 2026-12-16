#include "mmu.h"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <random>
#include <climits>

MMU mmu;

MMU::MMU()
    : current_policy(ReplPolicy::FIFO),
      total_references(0),
      total_hits(0),
      total_faults(0),
      total_replacements(0) {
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
    pt.entries.resize(pt.total_pages);

    pt.ref_string.reserve(burst_time);
    static std::random_device rd;
    static std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dist(0, pt.total_pages - 1);

    for (int i = 0; i < burst_time; ++i) {
        pt.ref_string.push_back(dist(gen));
    }

    page_tables[pid] = std::move(pt);
}

void MMU::accessPage(int pid, int page_num, int current_tick) {
    auto it = page_tables.find(pid);
    if (it == page_tables.end()) return;

    PageTable& pt = it->second;
    if (page_num < 0 || page_num >= pt.total_pages) return;

    total_references++;
    PageTableEntry& entry = pt.entries[page_num];

    MemoryEvent ev;
    ev.tick = current_tick;
    ev.pid = pid;
    ev.process_name = pt.process_name;
    ev.requested_page = page_num;
    ev.is_hit = false;
    ev.quota_full_fault = false;
    ev.replaced = false;
    ev.assigned_frame = -1;
    ev.victim_page = -1;
    ev.victim_frame = -1;
    ev.policy_used = current_policy;

    if (entry.present) {
        // PAGE HIT
        total_hits++;
        ev.is_hit = true;
        ev.assigned_frame = entry.frame_number;
        if (current_policy == ReplPolicy::LRU) {
            entry.last_used_tick = current_tick;
        }
        event_log.push_back(ev);
        return;
    }

    // PAGE FAULT
    total_faults++;

    if (pt.resident_count < MAX_RESIDENT_FRAMES) {
        int free_idx = -1;
        for (int i = 0; i < NUM_FRAMES; ++i) {
            if (ram[i].is_free) {
                free_idx = i;
                break;
            }
        }

        if (free_idx != -1) {
            ram[free_idx].is_free = false;
            ram[free_idx].pid = pid;
            ram[free_idx].page_number = page_num;

            entry.frame_number = free_idx;
            entry.present = true;
            entry.load_tick = current_tick;
            entry.last_used_tick = current_tick;
            pt.resident_count++;

            ev.assigned_frame = free_idx;
        }
    } else {
        // Cuota llena (3 marcos): reemplazo local FIFO o LRU
        ev.quota_full_fault = true;
        int victim_page = -1;
        int best_metric = INT_MAX;

        for (int p = 0; p < pt.total_pages; ++p) {
            const PageTableEntry& candidate = pt.entries[p];
            if (!candidate.present) continue;

            int metric = (current_policy == ReplPolicy::FIFO)
                             ? candidate.load_tick
                             : candidate.last_used_tick;

            if (metric < best_metric) {
                best_metric = metric;
                victim_page = p;
            }
        }

        if (victim_page != -1) {
            PageTableEntry& victim_entry = pt.entries[victim_page];
            int frame_idx = victim_entry.frame_number;

            victim_entry.present = false;
            victim_entry.frame_number = -1;

            ram[frame_idx].is_free = false;
            ram[frame_idx].pid = pid;
            ram[frame_idx].page_number = page_num;

            entry.frame_number = frame_idx;
            entry.present = true;
            entry.load_tick = current_tick;
            entry.last_used_tick = current_tick;

            ev.replaced = true;
            ev.assigned_frame = frame_idx;
            ev.victim_page = victim_page;
            ev.victim_frame = frame_idx;
            total_replacements++;
        }
    }

    event_log.push_back(ev);
}

void MMU::freeProcessFrames(int pid) {
    for (Frame& frame : ram) {
        if (!frame.is_free && frame.pid == pid) {
            frame.is_free = true;
            frame.pid = -1;
            frame.page_number = -1;
        }
    }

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

void MMU::printPageFaults() const {
    std::cout << "\nHISTORIAL DE FALLOS DE PÁGINA Y REEMPLAZOS:\n";
    if (event_log.empty()) {
        std::cout << "(Sin accesos a memoria registrados todavía)\n";
    } else {
        for (const MemoryEvent& ev : event_log) {
            std::cout << "[Tick " << ev.tick << "] PID " << ev.pid << " (" << ev.process_name
                      << ") -> Ref Pág " << ev.requested_page << ": ";
            if (ev.is_hit) {
                std::cout << "PAGE HIT -> En Marco " << ev.assigned_frame << "\n";
            } else if (ev.replaced) {
                std::string pol = (ev.policy_used == ReplPolicy::FIFO) ? "FIFO" : "LRU";
                std::cout << "PAGE FAULT (Cuota llena) -> REEMPLAZO " << pol
                          << ": Sale Pág " << ev.victim_page << " (Marco " << ev.victim_frame
                          << "), Entra Pág " << ev.requested_page << "\n";
            } else {
                std::cout << "PAGE FAULT -> Asignado Marco " << ev.assigned_frame << "\n";
            }
        }
    }

    double hit_pct = (total_references > 0)
                         ? (static_cast<double>(total_hits) / total_references) * 100.0
                         : 0.0;
    double fault_pct = (total_references > 0)
                           ? (static_cast<double>(total_faults) / total_references) * 100.0
                           : 0.0;

    std::cout << "\nRESUMEN DE MEMORIA:\n";
    std::cout << "Total Referencias: " << total_references << "\n";
    std::cout << std::fixed << std::setprecision(1);
    std::cout << "Page Hits        : " << total_hits << " (" << hit_pct << "%)\n";
    std::cout << "Page Faults      : " << total_faults << " (" << fault_pct << "%)\n";
    std::cout << "Total Reemplazos : " << total_replacements << "\n\n";
}

void MMU::cleanup() {
    for (Frame& f : ram) {
        f.is_free = true;
        f.pid = -1;
        f.page_number = -1;
    }
    page_tables.clear();
    event_log.clear();
    total_references = 0;
    total_hits = 0;
    total_faults = 0;
    total_replacements = 0;
}