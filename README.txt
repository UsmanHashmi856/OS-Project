MINI CPU SCHEDULER - OPERATING SYSTEMS LAB PROJECT


1. GROUP MEMBERS & CONTRIBUTIONS
- Afzal Khan (24i-2117) [Parts 1 - 3]:
  * Part 1: Input file parsing, validation, and job data structures.
  * Part 2: Scheduling algorithms (FCFS, SJF, SRTF, Round Robin) and tie-breaking logic.
  * Part 3: Live multithreaded execution (Arrival thread, Job threads, Dispatcher, mutex & semaphore sync).

- Usman Hashmi (24k-2014) [Parts 4 - 6]:
  * Part 4: Text Gantt chart generation, per-job/average metrics, and `all` mode comparison table.
  * Part 5: Logger child process (`fork()` + `pipe()` + `dup2()`) writing events to `schedule.log`.
  * Part 6: POSIX Shared Memory (`shm_open` + `mmap`) and separate `exec()`-ed Report process, plus test inputs & verification.

2. COMPILATION & EXECUTION
Compile all binaries (`scheduler`, `logger`, `report`) using:
  make

Run single algorithm:
  ./scheduler inputs/jobs1.txt fcfs
  ./scheduler inputs/jobs1.txt sjf
  ./scheduler inputs/jobs1.txt srtf
  ./scheduler inputs/jobs1.txt rr 2

Run comparison mode across all algorithms:
  ./scheduler inputs/jobs1.txt all 2

Clean build artifacts and logs:
  make clean

3. SYNCHRONIZATION & IPC ARCHITECTURE
- Mutex (`state_mutex`): Protects the Ready Queue (`ready_queue`, `rq_front`, `rq_rear`, `rq_count`), simulation clock (`current_time`), job state array (`jobs[]`), `completed_jobs`, and `simulation_done`.
- Unnamed Semaphores:
  - `run_sem[i]` (initial value 0): Per-job semaphore; job thread `i` blocks until posted by the dispatcher for a 1-unit CPU burst.
  - `done_sem` (initial value 0): Handshake semaphore posted by the arrival thread (after releasing arrivals) and by the active job thread (after completing 1 time unit).
  - `tick_sem` (initial value 0): Paces the arrival thread to match each discrete time unit of the dispatcher.
- Named Semaphore (`SEM_REPORT_READY`, initial value 0): Ensures `./report` waits until `./scheduler` finishes writing metrics into shared memory.
- Pipe + `fork()` + `dup2()`: Connects `scheduler` (write end) to `logger` (read end redirected to `STDIN_FILENO`), appending events to `schedule.log`.
- POSIX Shared Memory (`shm_open` + `mmap`): Transfers `SharedReportData` (per-job table, averages, context switches) from `scheduler` to the `exec()`-ed `report` process.

4. CONVENTIONS & ASSUMPTIONS
- 1 simulated time unit = 150 ms (`TIME_UNIT_US = 150000`).
- Ties are broken by earliest arrival time, then lexicographically smaller job ID.
- In Round Robin, if a job arrives at the exact time a running job's quantum expires, the newly arrived job enters the Ready Queue before the preempted job.
- Context switches count transitions from one job to a different job (excluding initial dispatch and transitions to/from IDLE).
