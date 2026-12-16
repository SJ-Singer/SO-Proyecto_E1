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

// Variable externa definida en cpuscheduler.cpp
extern bool is_simulation_running;
extern int simulation_speed_ms;

void printHelpMenu() {
    std::cout << "\n--- MANUAL DE USUARIO (CLI) ---\n";
    std::cout << "create <nombre> <burst> <tam_kb> [prio] : Crea un proceso y lo registra en la MMU.\n";
    std::cout << "load <archivo>                          : Carga lote (NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB).\n";
    std::cout << "ps                                      : Despliega la tabla de procesos.\n";
    std::cout << "pcb <PID>                               : Muestra detalle extendido del PCB.\n";
    std::cout << "set_sched <algoritmo> [quantum]         : Establece planificador (RR o SRTF).\n";
    std::cout << "set_speed <ms_por_tick>                 : Ajusta la velocidad del reloj.\n";
    std::cout << "set_repl <algoritmo>                    : Establece reemplazo de página (FIFO o LRU).\n";
    std::cout << "mem                                     : Muestra el mapa físico de la RAM (8 marcos).\n";
    std::cout << "pagetable <PID>                         : Muestra la tabla de páginas de un proceso.\n";
    std::cout << "pagefaults                              : Muestra historial de fallos y reemplazos.\n";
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
    int next_pid = 1;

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
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: create <nombre> <burst> <tam_kb> [prio]\n";
                continue;
            }

            std::string name = args[1];
            int burst = 0;
            int tam_kb = 0;
            int priority = 3; // Prioridad por defecto

            try {
                burst = std::stoi(args[2]);
                tam_kb = std::stoi(args[3]);
                if (burst <= 0 || tam_kb <= 0) {
                    throw std::invalid_argument("Burst y tam_kb deben ser mayores a 0");
                }

                if (args.size() == 5) {
                    priority = std::stoi(args[4]);
                    if (priority < 1 || priority > 5) {
                        throw std::invalid_argument("Prioridad fuera de rango");
                    }
                }
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: 'burst' y 'tam_kb' deben ser enteros > 0, y 'prio' entre 1 y 5.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);

            PCB* new_process = new PCB(next_pid, name, burst, priority, clock_ticks);
            process_table.push_back(new_process);
            // Firma en mmu.h: registerProcess(pid, name, size_kb, burst_time)
            mmu.registerProcess(next_pid, name, tam_kb, burst);

            std::cout << "Proceso '" << name << "' creado con éxito (PID: " << next_pid
                      << ", Tamaño: " << tam_kb << " KB).\n";
            next_pid++;

            pthread_mutex_unlock(&system_mutex);
        }
        // 2. LOAD: Formato 5 columnas -> NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB
        else if (command == "load") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: load <archivo>\n";
                continue;
            }

            std::string filename = args[1];
            std::ifstream file(filename);
            if (!file.is_open()) {
                std::cout << "[ERROR]: No se pudo abrir el archivo '" << filename << "'. Verifique la ruta y el nombre.\n";
                continue;
            }

            std::string file_line;
            int loaded_count = 0;
            int line_number = 0;

            while (std::getline(file, file_line)) {
                line_number++;
                if (file_line.empty() || file_line[0] == '#') {
                    continue;
                }

                for (char& c : file_line) {
                    if (c == ',') c = ' ';
                }

                std::stringstream file_ss(file_line);
                std::vector<std::string> file_args;
                std::string file_token;
                while (file_ss >> file_token) {
                    file_args.push_back(file_token);
                }

                if (file_args.size() != 5) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number
                              << " ignorada. Se esperaba: NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB\n";
                    continue;
                }

                std::string name = file_args[0];
                int burst = 0, priority = 3, arrival = 0, tam_kb = 0;

                try {
                    burst = std::stoi(file_args[1]);
                    priority = std::stoi(file_args[2]);
                    arrival = std::stoi(file_args[3]);
                    tam_kb = std::stoi(file_args[4]);

                    if (burst <= 0 || tam_kb <= 0 || priority < 1 || priority > 5 || arrival < 0) {
                        throw std::invalid_argument("Valores fuera de rango");
                    }
                } catch (...) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number << " ignorada (tipos o rangos inválidos).\n";
                    continue;
                }

                pthread_mutex_lock(&system_mutex);

                PCB* new_process = new PCB(next_pid, name, burst, priority, arrival);
                process_table.push_back(new_process);
                mmu.registerProcess(next_pid, name, tam_kb, burst);
                next_pid++;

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
                std::cout << "Política de reemplazo de páginas establecida en: FIFO.\n";
            } else if (args[1] == "LRU") {
                pthread_mutex_lock(&system_mutex);
                mmu.current_policy = ReplPolicy::LRU;
                pthread_mutex_unlock(&system_mutex);
                std::cout << "Política de reemplazo de páginas establecida en: LRU.\n";
            } else {
                std::cout << "[ERROR DE PARÁMETRO]: Algoritmo inválido. Use exactamente 'FIFO' o 'LRU'.\n";
            }
        }
        // 4. MEM: Mapa físico de RAM
        else if (command == "mem") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'mem' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            mmu.printMemoryMap();
            pthread_mutex_unlock(&system_mutex);
        }
        // 5. PAGETABLE: pagetable <PID>
        else if (command == "pagetable") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: pagetable <PID>\n";
                continue;
            }

            int pid = 0;
            try {
                pid = std::stoi(args[1]);
                if (pid <= 0) throw std::invalid_argument("PID inválido");
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: El PID debe ser un número entero positivo.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            mmu.printPageTable(pid);
            pthread_mutex_unlock(&system_mutex);
        }
        // 6. PAGEFAULTS: Historial cronológico de fallos y reemplazos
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
            try {
                pid = std::stoi(args[1]);
                if (pid <= 0) throw std::invalid_argument("PID inválido");
            } catch (...) {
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
                try {
                    quantum = std::stoi(args[2]);
                    if (quantum <= 0) throw std::invalid_argument("Quantum inválido");
                } catch (...) {
                    std::cout << "[ERROR DE TIPO]: El quantum debe ser un entero positivo.\n";
                    continue;
                }
            }

            pthread_mutex_lock(&system_mutex);
            bool ok = setSchedulerPolicy(args[1], quantum);
            pthread_mutex_unlock(&system_mutex);

            if (ok) {
                std::cout << "Algoritmo de planificación cambiado a " << args[1];
                if (args[1] == "RR") std::cout << " (Quantum: " << quantum << ")";
                std::cout << ".\n";
            } else {
                std::cout << "[ERROR DE PARÁMETRO]: Algoritmo no reconocido. Use RR o SRTF.\n";
            }
        }
        // 10. SET_SPEED <ms_por_tick>
        else if (command == "set_speed") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_speed <ms_por_tick>\n";
                continue;
            }
            try {
                int speed = std::stoi(args[1]);
                if (speed <= 0) throw std::invalid_argument("Velocidad inválida");
                pthread_mutex_lock(&system_mutex);
                simulation_speed_ms = speed;
                pthread_mutex_unlock(&system_mutex);
                std::cout << "Velocidad de simulación ajustada a " << speed << " ms por tick.\n";
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: La velocidad debe ser un entero positivo en ms.\n";
            }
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
        }
        else if (command == "pause") {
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
            pthread_mutex_lock(&system_mutex);
            printGanttDiagram();
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "stats") {
            if (args.size() != 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'stats' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            printSystemStats();
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "help") {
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
        }
        else {
            std::cout << "[ERROR]: Comando no reconocido ('" << command << "'). Escriba 'help' para ver el manual.\n";
        }
    }

    return nullptr;
}