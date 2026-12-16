#include "cli.h"
#include "globals.h"
#include "pcb.h"
#include "cpuscheduler.h"
#include "mmu.h"

#include <iostream>
#include <sstream>
#include <vector>
#include <string>
#include <fstream>
#include <stdexcept>

// Variables externas definidas en cpuscheduler.cpp
extern bool is_simulation_running;
extern int simulation_speed_ms;

namespace {

bool isBlankOrComment(const std::string& raw_line) {
    for (char c : raw_line) {
        if (c == '#') {
            return true;
        }
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
            return false;
        }
    }
    return true;
}

bool parsePositiveInt(const std::string& str, int& out) {
    try {
        size_t idx = 0;
        long val = std::stol(str, &idx, 10);
        if (idx != str.size() || val <= 0 || val > 2147483647L) {
            return false;
        }
        out = static_cast<int>(val);
        return true;
    } catch (...) {
        return false;
    }
}

bool parseNonNegativeInt(const std::string& str, int& out) {
    try {
        size_t idx = 0;
        long val = std::stol(str, &idx, 10);
        if (idx != str.size() || val < 0 || val > 2147483647L) {
            return false;
        }
        out = static_cast<int>(val);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

void printHelpMenu() {
    std::cout << "\n--- MANUAL DE USUARIO (CLI) ---\n";
    std::cout << "create <nombre> <burst> <tam_kb> [prio] : Crea un proceso y lo registra en la MMU.\n";
    std::cout << "load <archivo>                          : Carga lote (NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB).\n";
    std::cout << "set_repl <FIFO|LRU>                     : Establece política de reemplazo (por defecto: FIFO).\n";
    std::cout << "mem                                     : Muestra el mapa físico de la RAM (64 KB / 8 marcos).\n";
    std::cout << "pagetable <PID>                         : Muestra la tabla de páginas y secuencia de un proceso.\n";
    std::cout << "pagefaults                              : Muestra historial de fallos, reemplazos y resumen.\n";
    std::cout << "ps                                      : Despliega la tabla de procesos.\n";
    std::cout << "pcb <PID>                               : Muestra detalle extendido del PCB.\n";
    std::cout << "set_sched <algoritmo> [quantum]         : Establece planificador (RR o SRTF).\n";
    std::cout << "set_speed <ms_por_tick>                 : Ajusta la velocidad del reloj.\n";
    std::cout << "start                                   : Inicia/reanuda el Motor de CPU.\n";
    std::cout << "pause                                   : Pausa el reloj de la CPU.\n";
    std::cout << "gantt                                   : Imprime diagrama de Gantt actual.\n";
    std::cout << "stats                                   : Muestra métricas globales del sistema.\n";
    std::cout << "help                                    : Muestra este manual.\n";
    std::cout << "exit                                    : Libera memoria y cierra el simulador.\n";
    std::cout << "-------------------------------\n";
}

void* cliThreadRoutine(void* arg) {
    (void)arg;
    std::string line;

    std::cout << "=== Simulador de Kernel - Shell CLI Iniciada ===\n";
    std::cout << "Escriba 'help' para ver la lista de comandos disponibles.\n";

    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, line)) {
            break;
        }

        std::stringstream ss(line);
        std::vector<std::string> args;
        std::string token;
        while (ss >> token) {
            args.push_back(token);
        }

        if (args.empty()) {
            continue;
        }

        const std::string& command = args[0];

        // 1. CREATE: create <nombre> <burst> <tam_kb> [prio]
        if (command == "create") {
            if (args.size() < 4 || args.size() > 5) {
                std::cout << "[ERROR DE SINTAXIS]: Parámetros insuficientes o excesivos.\n"
                          << "Uso correcto: create <nombre> <burst_time> <tam_kb> [prioridad]\n";
                continue;
            }

            std::string name = args[1];
            int burst = 0;
            int tam_kb = 0;
            int priority = 3;

            bool valid = parsePositiveInt(args[2], burst) && parsePositiveInt(args[3], tam_kb);
            if (valid && args.size() == 5) {
                valid = parsePositiveInt(args[4], priority) && (priority >= 1 && priority <= 5);
            }

            if (!valid) {
                std::cout << "[ERROR DE TIPO]: 'burst' y 'tam_kb' deben ser enteros positivos, "
                          << "y 'prioridad' un entero entre 1 y 5.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            int assigned_pid = next_pid++;
            int arrival = clock_ticks;
            PCB* new_process = new PCB(assigned_pid, name, burst, priority, arrival);
            process_table.push_back(new_process);
            mmu.registerProcess(assigned_pid, name, tam_kb, burst);
            pthread_mutex_unlock(&system_mutex);

            std::cout << "Proceso '" << name << "' creado con éxito (PID: " << assigned_pid
                      << ", Tamaño: " << tam_kb << " KB).\n";
        }
        // 2. LOAD: load <archivo> -> NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB
        else if (command == "load") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: load <archivo>\n";
                continue;
            }

            const std::string& filename = args[1];
            std::ifstream file(filename);
            if (!file.is_open()) {
                std::cout << "[ERROR]: No se pudo abrir el archivo '" << filename
                          << "'. Verifique la ruta y el nombre.\n";
                continue;
            }

            std::string file_line;
            int loaded_count = 0;
            int line_number = 0;

            while (std::getline(file, file_line)) {
                line_number++;
                if (isBlankOrComment(file_line)) {
                    continue;
                }

                for (char& c : file_line) {
                    if (c == ',') {
                        c = ' ';
                    }
                }

                std::stringstream file_ss(file_line);
                std::vector<std::string> file_args;
                std::string file_token;
                while (file_ss >> file_token) {
                    file_args.push_back(file_token);
                }

                if (file_args.size() != 5) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number
                              << " ignorada (formato incorrecto). Se esperaba: "
                              << "<nombre>, <burst>, <prioridad>, <arrival_time>, <tam_kb>\n";
                    continue;
                }

                std::string name = file_args[0];
                int burst = 0;
                int priority = 0;
                int arrival = 0;
                int tam_kb = 0;

                bool valid_row = parsePositiveInt(file_args[1], burst) &&
                                 parsePositiveInt(file_args[2], priority) &&
                                 (priority >= 1 && priority <= 5) &&
                                 parseNonNegativeInt(file_args[3], arrival) &&
                                 parsePositiveInt(file_args[4], tam_kb);

                if (!valid_row) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number
                              << " ignorada (tipos o rangos inválidos).\n";
                    continue;
                }

                pthread_mutex_lock(&system_mutex);
                int assigned_pid = next_pid++;
                PCB* new_process = new PCB(assigned_pid, name, burst, priority, arrival);
                process_table.push_back(new_process);
                mmu.registerProcess(assigned_pid, name, tam_kb, burst);
                pthread_mutex_unlock(&system_mutex);

                loaded_count++;
            }

            file.close();
            std::cout << "Carga por lotes exitosa. Se insertaron " << loaded_count
                      << " procesos desde '" << filename << "'.\n";
        }
        // 3. SET_REPL: set_repl <FIFO|LRU>
        else if (command == "set_repl") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_repl <FIFO|LRU>\n";
                continue;
            }

            if (args[1] == "FIFO") {
                pthread_mutex_lock(&system_mutex);
                mmu.current_policy = ReplPolicy::FIFO;
                pthread_mutex_unlock(&system_mutex);
                std::cout << "Política de reemplazo cambiada a FIFO.\n";
            } else if (args[1] == "LRU") {
                pthread_mutex_lock(&system_mutex);
                mmu.current_policy = ReplPolicy::LRU;
                pthread_mutex_unlock(&system_mutex);
                std::cout << "Política de reemplazo cambiada a LRU.\n";
            } else {
                std::cout << "[ERROR DE PARÁMETRO]: Política no reconocida. Algoritmos válidos: FIFO, LRU.\n";
            }
        }
        // 4. MEM
        else if (command == "mem") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'mem' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            mmu.printMemoryMap();
            pthread_mutex_unlock(&system_mutex);
        }
        // 5. PAGETABLE <PID>
        else if (command == "pagetable") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: pagetable <PID>\n";
                continue;
            }

            int pid = 0;
            if (!parsePositiveInt(args[1], pid)) {
                std::cout << "[ERROR DE TIPO]: El PID debe ser un número entero positivo.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            mmu.printPageTable(pid);
            pthread_mutex_unlock(&system_mutex);
        }
        // 6. PAGEFAULTS
        else if (command == "pagefaults") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'pagefaults' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            mmu.printPageFaults();
            pthread_mutex_unlock(&system_mutex);
        }
        // 7. PS
        else if (command == "ps") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'ps' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            if (process_table.empty()) {
                std::cout << "No hay procesos registrados en el sistema.\n";
            } else {
                std::cout << "\nNOMBRE         ESTADO      PID     BURST RESTANTE    PRIORIDAD\n";
                for (const PCB* p : process_table) {
                    p->printSummary();
                }
                std::cout << "\n";
            }
            pthread_mutex_unlock(&system_mutex);
        }
        // 8. PCB <PID>
        else if (command == "pcb") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: pcb <PID>\n";
                continue;
            }
            int pid = 0;
            if (!parsePositiveInt(args[1], pid)) {
                std::cout << "[ERROR DE TIPO]: El PID debe ser un número entero positivo.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            PCB* p = findProcessByPID(pid);
            if (p == nullptr) {
                std::cout << "[ERROR]: No se encontró ningún proceso con el PID " << pid << ".\n";
            } else {
                p->printDetail();
            }
            pthread_mutex_unlock(&system_mutex);
        }
        // 9. SET_SCHED <algoritmo> [quantum]
        else if (command == "set_sched") {
            if (args.size() < 2 || args.size() > 3) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_sched <RR|SRTF> [quantum]\n";
                continue;
            }
            int quantum = 2;
            if (args.size() == 3) {
                if (!parsePositiveInt(args[2], quantum)) {
                    std::cout << "[ERROR DE TIPO]: El quantum debe ser un entero positivo.\n";
                    continue;
                }
            }

            pthread_mutex_lock(&system_mutex);
            bool ok = setSchedulerPolicy(args[1], quantum);
            pthread_mutex_unlock(&system_mutex);

            if (ok) {
                std::cout << "Algoritmo de planificación cambiado a " << args[1];
                if (args[1] == "RR") {
                    std::cout << " (Quantum: " << quantum << ")";
                }
                std::cout << ".\n";
            } else {
                std::cout << "[ERROR DE PARÁMETRO]: Algoritmo no reconocido o quantum inválido. "
                          << "Algoritmos válidos: RR, SRTF.\n";
            }
        }
        // 10. SET_SPEED <ms_por_tick>
        else if (command == "set_speed") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_speed <ms_por_tick>\n";
                continue;
            }
            int speed = 0;
            if (!parsePositiveInt(args[1], speed)) {
                std::cout << "[ERROR DE TIPO]: La velocidad debe ser un número entero positivo en milisegundos.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            simulation_speed_ms = speed;
            pthread_mutex_unlock(&system_mutex);
            std::cout << "Velocidad de simulación ajustada a " << speed << " ms por tick.\n";
        }
        // 11. START / PAUSE
        else if (command == "start") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'start' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            is_simulation_running = true;
            pthread_mutex_unlock(&system_mutex);
            std::cout << "Motor de Scheduling INICIADO/REANUDADO.\n";
        } else if (command == "pause") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'pause' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            is_simulation_running = false;
            pthread_mutex_unlock(&system_mutex);
            std::cout << "Motor de Scheduling PAUSADO.\n";
        }
        // 12. GANTT / STATS / HELP
        else if (command == "gantt") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'gantt' no recibe parámetros.\n";
                continue;
            }
            printGanttDiagram();
        } else if (command == "stats") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'stats' no recibe parámetros.\n";
                continue;
            }
            printSystemStats();
        } else if (command == "help") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'help' no recibe parámetros.\n";
                continue;
            }
            printHelpMenu();
        }
        // 13. EXIT
        else if (command == "exit") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'exit' no recibe parámetros.\n";
                continue;
            }
            std::cout << "Cerrando la simulación y liberando memoria compartida...\n";
            pthread_mutex_lock(&system_mutex);
            system_running = false;
            is_simulation_running = false;
            cleanupProcesses();
            mmu.cleanup();
            pthread_mutex_unlock(&system_mutex);
            break;
        } else {
            std::cout << "[ERROR]: Comando no reconocido ('" << command
                      << "'). Escriba 'help' para ver el manual.\n";
        }
    }

    return nullptr;
}