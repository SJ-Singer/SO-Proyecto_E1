#include "cli.h"
#include "globals.h"
#include "cpuscheduler.h"
#include "mmu.h"
#include <iostream>
#include <string>
#include <sstream>
#include <vector>
#include <iomanip>
#include <fstream>

void* cliThreadRoutine(void* arg) {
    std::string line;
    
    std::cout << "\n=== Simulador de Kernel - Shell CLI Iniciada ===\n";
    std::cout << "Escriba 'help' para ver la lista de comandos disponibles.\n";

    // Bucle principal del Hilo CLI
    while (true) {
        std::cout << "> ";
        
        // Captura segura: Leemos la línea entera, incluyendo espacios
        if (!std::getline(std::cin, line)) {
            break; // Salida de seguridad si el flujo EOF es forzado
        }

        // Evitar procesar líneas vacías (si el usuario solo presiona Enter)
        if (line.empty()) {
            continue;
        }

        // --- MOTOR DE PARSING ---
        // Utilizamos un stringstream para dividir la línea en palabras (tokens)
        std::stringstream ss(line);
        std::string token;
        std::vector<std::string> args;

        while (ss >> token) {
            args.push_back(token);
        }

        if (args.empty()) {
            continue;
        }

        // El primer token siempre es el comando principal
        std::string command = args[0];

        // --- VALIDACIÓN Y EJECUCIÓN DE COMANDOS (Ordenados según el menú 'help') ---
        
        if (command == "help") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'help' no recibe parámetros.\n";
                continue;
            }
            std::cout << "\n--- MANUAL DE USUARIO (CLI) ---\n";
            // Nota: El create ahora debe recibir <tam_kb> para la Fase II
            std::cout << "create <nombre> <burst> <tam_kb> [prio]   : Crea un nuevo proceso.\n";
            std::cout << "load <archivo>                   : Lee un archivo de traza e inserta sus procesos \n";
            std::cout << "ps                               : Despliega la tabla de procesos.\n";
            std::cout << "pcb <PID>                        : Muestra detalle extendido del PCB.\n";
            std::cout << "set_sched <algoritmo> [quantum]  : Establece el algoritmo de planificacion (RR o SRTF)\n";
            std::cout << "set_speed <ms_por_tick>          : Ajusta la velocidad del reloj.\n";
            std::cout << "start                            : Inicia/reanuda el Motor de CPU.\n";
            std::cout << "pause                            : Pausa el reloj de la CPU.\n";
            std::cout << "gantt                            : Imprime diagrama de Gantt actual.\n";
            std::cout << "stats                            : Muesta méticas globales del sistema.\n";
            // Nota: Estos son para la Fase II
            std::cout << "set_repl <FIFO|LRU>              : Establece la política de reemplazo de páginas.\n";
            std::cout << "mem                              : Muestra el mapa físico de la RAM (8 marcos).\n";
            std::cout << "pagetable <PID>                  : Muestra la tabla de páginas y referencias del PID.\n";
            std::cout << "pagefaults                       : Muestra historial de fallos de página y resumen.\n";
            //--------------------------------------------------------------------------------------------
            std::cout << "help                             : Muestra este manual.\n";
            std::cout << "exit                             : Libera memoria y cierra el simulador.\n";
            std::cout << "-------------------------------\n";
        } 
        else if (command == "create") {
            // Validación 1: Cantidad de parámetros (Fase II incluye tam_kb obligatorio)
            if (args.size() < 4 || args.size() > 5) {
                std::cout << "[ERROR DE SINTAXIS]: Parámetros insuficientes o excesivos.\n";
                std::cout << "Uso correcto: create <nombre> <burst_time> <tam_kb> [prioridad]\n";
                continue;
            }

            std::string name = args[1];
            int burst = 0;
            int tam_kb = 0;
            int priority = 3; // Prioridad por defecto según requerimientos

            // Validación 2: Tipos de datos numéricos y rangos
            try {
                burst = std::stoi(args[2]);
                tam_kb = std::stoi(args[3]);
                if (burst <= 0 || tam_kb <= 0) {
                    throw std::invalid_argument("Burst time y tam_kb deben ser mayores a 0");
                }
                
                if (args.size() == 5) {
                    priority = std::stoi(args[4]);
                    if (priority < 1 || priority > 5) {
                        throw std::invalid_argument("La prioridad debe estar entre 1 y 5");
                    }
                }
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: 'burst' y 'tam_kb' deben ser enteros positivos, y 'prioridad' un entero entre 1 y 5.\n";
                continue;
            }

            // SECCIÓN CRÍTICA: Escritura en la memoria compartida (PCB + MMU)
            pthread_mutex_lock(&system_mutex);
            
            PCB* new_process = new PCB(next_pid, name, burst, priority, clock_ticks);
            process_table.push_back(new_process);
            mmu.registerProcess(new_process->pid, name, tam_kb, burst);
            next_pid++;
            
            std::cout << "Proceso '" << name << "' creado con éxito (PID: " << new_process->pid
                      << ", Tamaño: " << tam_kb << " KB).\n";

            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "load") { // Lógica del comando load (5 columnas - Fase II)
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

            // Procesar el archivo línea por línea
            while (std::getline(file, file_line)) {
                line_number++;
                
                // Ignorar líneas vacías o comentarios (que empiecen con #)
                if (file_line.empty() || file_line[0] == '#') {
                    continue;
                }

                // 1. Limpieza: Transformar comas en espacios para facilitar el parsing
                for (char& c : file_line) {
                    if (c == ',') c = ' ';
                }

                std::stringstream file_ss(file_line);
                std::vector<std::string> file_args;
                std::string file_token;

                while (file_ss >> file_token) {
                    file_args.push_back(file_token);
                }

                // 2. Validación de 5 argumentos exactos (NOMBRE, BURST, PRIO, ARRIVAL, TAM_KB)
                if (file_args.size() != 5) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number
                              << " ignorada (formato incorrecto). Se esperaba: <nombre>, <burst>, <prioridad>, <arrival_time>, <tam_kb>\n";
                    continue;
                }

                std::string name = file_args[0];
                int burst = 0;
                int priority = 3; 
                int arrival = 0;
                int tam_kb = 0;

                try {
                    burst = std::stoi(file_args[1]);
                    priority = std::stoi(file_args[2]);
                    arrival = std::stoi(file_args[3]);
                    tam_kb = std::stoi(file_args[4]);

                    if (burst <= 0) {
                        throw std::invalid_argument("Burst negativo o cero");
                    }
                    if (priority < 1 || priority > 5) {
                        throw std::invalid_argument("Prioridad fuera de rango");
                    }
                    if (arrival < 0) {
                        throw std::invalid_argument("Tiempo de llegada negativo");
                    }
                    if (tam_kb <= 0) {
                        throw std::invalid_argument("Tamaño en KB negativo o cero");
                    }
                } catch (...) {
                    std::cout << "[ADVERTENCIA]: Línea " << line_number << " ignorada (tipos numéricos inválidos).\n";
                    continue;
                }

                // SECCIÓN CRÍTICA: Instanciar PCB y registrar en MMU de forma atómica
                pthread_mutex_lock(&system_mutex);
                
                PCB* new_process = new PCB(next_pid, name, burst, priority, arrival);
                process_table.push_back(new_process);
                mmu.registerProcess(new_process->pid, name, tam_kb, burst);
                next_pid++;
                
                pthread_mutex_unlock(&system_mutex);
                
                loaded_count++;
            }

            file.close();
            std::cout << "Carga por lotes exitosa. Se insertaron " << loaded_count << " procesos desde '" << filename << "'.\n";
        }
        else if (command == "ps") {
            // Validación: ps no debe recibir argumentos adicionales
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'ps' no recibe parámetros.\n";
                continue;
            }

            // SECCIÓN CRÍTICA: Bloqueamos el mutex antes de leer
            pthread_mutex_lock(&system_mutex);

            // Imprimimos el encabezado con el formato exacto requerido
            std::cout << "\n";
            std::cout << std::left << std::setw(15) << "NOMBRE"
                      << std::setw(12) << "ESTADO"
                      << std::setw(8)  << "PID"
                      << std::setw(18) << "BURST RESTANTE"
                      << std::setw(10) << "PRIORIDAD\n";

            for (const PCB* proc : process_table) {
                proc->printSummary();
            }
            std::cout << "\n";

            // FIN SECCIÓN CRÍTICA: Desbloqueamos el mutex
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "pcb") {
            // Validación 1: Cantidad de argumentos (comando + PID = 2)
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Parámetros insuficientes o excesivos.\n";
                std::cout << "Uso correcto: pcb <PID>\n";
                continue;
            }

            int target_pid = -1;
            
            // Validación 2: Type Safety (Conversión de String a Int segura)
            try {
                target_pid = std::stoi(args[1]);
                if (target_pid <= 0) {
                    throw std::invalid_argument("El PID debe ser positivo"); // Forzamos el catch
                }
            } catch (...) {
                // Atrapa cualquier error si el usuario introduce letras o números inválidos
                std::cout << "[ERROR DE TIPO]: El PID debe ser un número entero positivo.\n";
                continue;
            }

            // SECCIÓN CRÍTICA: Bloqueamos el mutex para buscar e imprimir
            pthread_mutex_lock(&system_mutex);
            
            PCB* proc = findProcessByPID(target_pid);
            if (proc != nullptr) {
                proc->printDetail();
            } else {
                std::cout << "[ERROR]: No se encontró ningún proceso con el PID " << target_pid << " en el sistema.\n";
            }

            // FIN SECCIÓN CRÍTICA: Desbloqueamos el mutex
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "set_sched") {
            if (args.size() < 2 || args.size() > 3) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_sched <RR|SRTF> [quantum]\n";
                continue;
            }

            std::string algo = args[1];
            int quantum = 2; // Valor por defecto exigido

            if (args.size() == 3) {
                try {
                    quantum = std::stoi(args[2]);
                } catch (...) {
                    std::cout << "[ERROR DE TIPO]: El quantum debe ser un número entero positivo.\n";
                    continue;
                }
            }

            pthread_mutex_lock(&system_mutex);
            bool success = setSchedulerPolicy(algo, quantum);
            pthread_mutex_unlock(&system_mutex);

            if (success) {
                std::cout << "Algoritmo de planificación cambiado a " << algo 
                        << " (Quantum: " << quantum << ").\n";
            } else {
                std::cout << "[ERROR DE PARAMETRO]: Algoritmo no reconocido o quantum inválido. Algoritmos válidos: RR, SRTF.\n";
            }
        }
        else if (command == "set_speed") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_speed <ms_por_tick>\n";
                continue;
            }

            int speed = 0;
            try {
                speed = std::stoi(args[1]);
                if (speed <= 0) {
                    throw std::invalid_argument("La velocidad debe ser positiva");
                }
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: La velocidad debe ser un número entero positivo en milisegundos.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            simulation_speed_ms = speed;
            pthread_mutex_unlock(&system_mutex);
            
            std::cout << "Velocidad de simulación ajustada a " << speed << " ms por tick.\n";
        }
        else if (command == "start") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'start' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            is_simulation_running = true;
            pthread_mutex_unlock(&system_mutex);
            std::cout << "Motor de Scheduling INICIADO/REANUDADO.\n";
        }
        else if (command == "pause") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'pause' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            is_simulation_running = false;
            pthread_mutex_unlock(&system_mutex);
            std::cout << "Motor de Scheduling PAUSADO.\n";
        }
        else if (command == "gantt") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'gantt' no recibe parámetros.\n";
                continue;
            }
            printGanttDiagram();
        }
        else if (command == "stats") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'stats' no recibe parámetros.\n";
                continue;
            }
            printSystemStats();
        }
        // --- COMANDOS DE MEMORIA (FASE II) ---
        else if (command == "set_repl") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Uso correcto: set_repl <FIFO|LRU>\n";
                continue;
            }

            std::string policy = args[1];
            pthread_mutex_lock(&system_mutex);
            if (policy == "FIFO") {
                mmu.current_policy = ReplPolicy::FIFO;
                std::cout << "Política de reemplazo cambiada a FIFO.\n";
            } else if (policy == "LRU") {
                mmu.current_policy = ReplPolicy::LRU;
                std::cout << "Política de reemplazo cambiada a LRU.\n";
            } else {
                std::cout << "[ERROR DE PARAMETRO]: Política no reconocida. Algoritmos válidos: FIFO, LRU.\n";
            }
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "mem") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'mem' no recibe parámetros.\n";
                continue;
            }
            pthread_mutex_lock(&system_mutex);
            mmu.printMemoryMap();
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "pagetable") {
            if (args.size() != 2) {
                std::cout << "[ERROR DE SINTAXIS]: Parámetros insuficientes o excesivos.\n";
                std::cout << "Uso correcto: pagetable <PID>\n";
                continue;
            }

            int target_pid = -1;
            try {
                target_pid = std::stoi(args[1]);
                if (target_pid <= 0) {
                    throw std::invalid_argument("El PID debe ser positivo");
                }
            } catch (...) {
                std::cout << "[ERROR DE TIPO]: El PID debe ser un número entero positivo.\n";
                continue;
            }

            pthread_mutex_lock(&system_mutex);
            mmu.printPageTable(target_pid);
            pthread_mutex_unlock(&system_mutex);
        }
        else if (command == "pagefaults") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'pagefaults' no recibe parámetros.\n";
                continue;
            }
            // Pendiente de enlazar con el método de historial de fallos (FIFO/LRU)
            std::cout << "[INFO]: El historial de 'pagefaults' se activará al integrar los algoritmos de reemplazo.\n";
        }
        else if (command == "exit") {
            if (args.size() > 1) {
                std::cout << "[ERROR DE SINTAXIS]: El comando 'exit' no recibe parámetros.\n";
                continue;
            }
            std::cout << "Cerrando la simulación y liberando memoria compartida...\n";

            // 1. Detener de forma limpia los hilos y limpiar estructuras de la MMU
            pthread_mutex_lock(&system_mutex);
            system_running = false;
            is_simulation_running = false;
            mmu.cleanup();
            pthread_mutex_unlock(&system_mutex);

            // 2. Liberar la memoria dinámica de los PCBs
            cleanupProcesses(); 

            // 3. Romper el bucle de la CLI para finalizar el hilo
            break; 
        }
        else {
            std::cout << "[ERROR]: Comando no reconocido ('" << command << "'). Escriba 'help' para ver el manual.\n";
        }
    }
    return nullptr;
}